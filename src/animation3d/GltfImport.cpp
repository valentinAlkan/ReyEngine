#include "GltfImport.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include "rey_cgltf.h"

using namespace ReyEngine::Animation3D;

namespace {
   struct Free {void operator()(rey_cgltf_data* d) const {rey_cgltf_free(d);}};
   using Data = std::unique_ptr<rey_cgltf_data, Free>;

   std::string resultName(rey_cgltf_result r){
      switch (r) {
         case rey_cgltf_result_data_too_short: return "data too short";
         case rey_cgltf_result_unknown_format: return "not glTF";
         case rey_cgltf_result_invalid_json: return "invalid JSON";
         case rey_cgltf_result_invalid_gltf: return "invalid glTF";
         case rey_cgltf_result_invalid_options: return "invalid options";
         case rey_cgltf_result_file_not_found: return "file not found";
         case rey_cgltf_result_io_error: return "can't be read";
         case rey_cgltf_result_out_of_memory: return "out of memory";
         case rey_cgltf_result_legacy_gltf: return "glTF 1 (only glTF 2 is read)";
         default: return "error " + std::to_string((int)r);
      }
   }

   std::vector<float> readFloats(const rey_cgltf_accessor* a){
      std::vector<float> out(rey_cgltf_accessor_unpack_floats(a, nullptr, 0));
      rey_cgltf_accessor_unpack_floats(a, out.data(), out.size());
      return out;
   }

   Trs localRest(const rey_cgltf_node* n, float scale){
      Trs t;
      if (n->has_matrix) {
         Mat4 m;
         std::copy(n->matrix, n->matrix + 16, m.m.begin());
         t = m.toTrs();
      } else {
         if (n->has_translation) t.translation = {n->translation[0], n->translation[1], n->translation[2]};
         if (n->has_rotation) t.rotation = Quat{n->rotation[0], n->rotation[1], n->rotation[2], n->rotation[3]}.normalized();
         if (n->has_scale) t.scale = {n->scale[0], n->scale[1], n->scale[2]};
      }
      t.translation = t.translation * scale;
      return t;
   }

   int depth(const rey_cgltf_node* n){
      int d = 0;
      for (; n->parent; n = n->parent) d++;
      return d;
   }

   /////////////////////////////////////////////////////////////////////////////////////////
   /// an image's bytes: in the file's buffers, in a data: URI, or a file beside the model's (none from memory)
   std::expected<SkinnedImage, std::string> imageBytes(const rey_cgltf_image& image, const rey_cgltf_options& options, const char* path){
      SkinnedImage out;
      if (image.mime_type) out.mimeType = image.mime_type;
      if (image.buffer_view) {
         const uint8_t* bytes = rey_cgltf_buffer_view_data(image.buffer_view);
         if (!bytes) return std::unexpected(std::string("an image's buffer has no data"));
         out.bytes.resize(image.buffer_view->size);
         std::memcpy(out.bytes.data(), bytes, out.bytes.size());
         return out;
      }
      if (!image.uri) return std::unexpected(std::string("an image with neither data nor a URI"));
      const std::string uri = image.uri;
      if (uri.starts_with("data:")) {
         const size_t comma = uri.find(";base64,");
         if (comma == std::string::npos) return std::unexpected(std::string("an image's data: URI isn't base64"));
         if (out.mimeType.empty()) out.mimeType = uri.substr(5, comma - 5);
         const char* base64 = uri.c_str() + comma + 8;
         size_t length = std::strlen(base64), size = length / 4 * 3;
         if (length >= 1 && base64[length - 1] == '=') size--;
         if (length >= 2 && base64[length - 2] == '=') size--;
         void* decoded = nullptr;
         if (rey_cgltf_load_buffer_base64(&options, size, base64, &decoded) != rey_cgltf_result_success) return std::unexpected(std::string("an image's data: URI can't be decoded"));
         out.bytes.resize(size);
         std::memcpy(out.bytes.data(), decoded, size);
         std::free(decoded);
         return out;
      }
      if (!path) return std::unexpected("an image in a file of its own (" + uri + "), from a model in memory");
      const std::filesystem::path file = std::filesystem::path(path).parent_path() / uri;
      std::ifstream in(file, std::ios::binary);
      if (!in) return std::unexpected("image " + file.string() + " can't be read");
      std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      out.bytes.resize(raw.size());
      std::memcpy(out.bytes.data(), raw.data(), raw.size());
      return out;
   }

   /////////////////////////////////////////////////////////////////////////////////////////
   std::expected<SkinnedModelData, std::string> build(const rey_cgltf_data& data, const GltfImportOptions& options, const rey_cgltf_options& parseOptions, const char* path){
      // the skin
      const rey_cgltf_skin* skin = nullptr;
      for (size_t i = 0; i < data.skins_count; i++) {
         const char* name = data.skins[i].name ? data.skins[i].name : "";
         if (options.skin.empty() || options.skin == name) {skin = &data.skins[i]; break;}
      }
      if (!skin) return std::unexpected(options.skin.empty() ? std::string("no skin") : "no skin named " + options.skin);
      if (skin->joints_count == 0) return std::unexpected(std::string("the skin has no joints"));
      const float s = options.scale;

      // its bones: the joints, and every node above them, parents first (shallower first, then in the file's order)
      std::vector<const rey_cgltf_node*> nodes;
      for (size_t j = 0; j < skin->joints_count; j++) {
         for (const rey_cgltf_node* n = skin->joints[j]; n; n = n->parent) {
            if (std::find(nodes.begin(), nodes.end(), n) == nodes.end()) nodes.push_back(n);
         }
      }
      std::stable_sort(nodes.begin(), nodes.end(), [&data](auto a, auto b){
         const int da = depth(a), db = depth(b);
         return da != db ? da < db : (a - data.nodes) < (b - data.nodes);
      });
      std::map<const rey_cgltf_node*, size_t> boneOf;
      std::vector<std::optional<Mat4>> inverseBinds(nodes.size());
      if (skin->inverse_bind_matrices && skin->inverse_bind_matrices->count < skin->joints_count) {
         return std::unexpected(std::string("the skin has fewer inverse bind matrices than joints"));
      }
      for (size_t i = 0; i < nodes.size(); i++) boneOf[nodes[i]] = i;
      for (size_t j = 0; j < skin->joints_count; j++) {
         Mat4 m;
         if (skin->inverse_bind_matrices) rey_cgltf_accessor_read_float(skin->inverse_bind_matrices, j, m.m.data(), 16);
         for (int r = 0; r < 3; r++) m.m[12 + r] *= s; //the model scaled by s: S m S⁻¹
         inverseBinds[boneOf[skin->joints[j]]] = m;
      }
      SkinnedModelData model;
      model.skeleton = std::make_shared<Skeleton>();
      std::map<const rey_cgltf_image*, int> imageOf; //(each image once, however many materials use it)
      for (size_t i = 0; i < nodes.size(); i++) {
         const rey_cgltf_node* n = nodes[i];
         std::string name = n->name && *n->name ? n->name : "node" + std::to_string(n - data.nodes);
         if (model.skeleton->find(name)) name += "#" + std::to_string(n - data.nodes);
         const int parent = n->parent ? (int)boneOf.at(n->parent) : NO_BONE;
         if (!model.skeleton->addBone(name, parent, localRest(n, s), inverseBinds[i])) {
            return std::unexpected("bone " + name + " can't be added");
         }
      }

      // the meshes bound to it
      for (size_t ni = 0; ni < data.nodes_count; ni++) {
         const rey_cgltf_node& node = data.nodes[ni];
         if (node.skin != skin || !node.mesh) continue;
         const rey_cgltf_mesh& mesh = *node.mesh;
         for (size_t pi = 0; pi < mesh.primitives_count; pi++) {
            const rey_cgltf_primitive& p = mesh.primitives[pi];
            if (p.type != rey_cgltf_primitive_type_triangles) continue;
            SkinnedMeshData part;
            part.name = std::string(mesh.name ? mesh.name : "mesh" + std::to_string(node.mesh - data.meshes));
            if (mesh.primitives_count > 1) part.name += "." + std::to_string(pi);
            if (p.material) {
               if (p.material->name) part.material = p.material->name;
               if (p.material->has_pbr_metallic_roughness) {
                  std::copy(p.material->pbr_metallic_roughness.base_color_factor, p.material->pbr_metallic_roughness.base_color_factor + 4, part.baseColor.begin());
                  const rey_cgltf_texture* texture = p.material->pbr_metallic_roughness.base_color_texture.texture;
                  if (texture && texture->image) {
                     auto [at, added] = imageOf.try_emplace(texture->image, (int)model.images.size());
                     if (added) {
                        auto image = imageBytes(*texture->image, parseOptions, path);
                        if (!image) return std::unexpected(part.name + ": " + image.error());
                        model.images.push_back(std::move(*image));
                     }
                     part.image = at->second;
                  }
               }
            }
            const rey_cgltf_accessor *positions = nullptr, *normals = nullptr, *texcoords = nullptr, *joints = nullptr, *weights = nullptr;
            for (size_t ai = 0; ai < p.attributes_count; ai++) {
               const rey_cgltf_attribute& a = p.attributes[ai];
               switch (a.type) {
                  case rey_cgltf_attribute_type_position: positions = a.data; break;
                  case rey_cgltf_attribute_type_normal: normals = a.data; break;
                  case rey_cgltf_attribute_type_texcoord: if (a.index == 0) texcoords = a.data; break;
                  case rey_cgltf_attribute_type_joints: if (a.index == 0) joints = a.data; break;
                  case rey_cgltf_attribute_type_weights: if (a.index == 0) weights = a.data; break;
                  default: break;
               }
            }
            if (!positions) return std::unexpected(part.name + " has no positions");
            const size_t n = positions->count;
            for (const rey_cgltf_accessor* a : {normals, texcoords, joints, weights}) {
               if (a && a->count != n) return std::unexpected(part.name + "'s attributes have different counts");
            }
            part.positions.resize(n);
            for (size_t v = 0; v < n; v++) {
               float f[3];
               rey_cgltf_accessor_read_float(positions, v, f, 3);
               part.positions[v] = V3(f[0], f[1], f[2]) * s;
            }
            if (normals) {
               part.normals.resize(n);
               for (size_t v = 0; v < n; v++) {
                  float f[3];
                  rey_cgltf_accessor_read_float(normals, v, f, 3);
                  part.normals[v] = {f[0], f[1], f[2]};
               }
            }
            if (texcoords) {
               part.texcoords.resize(n);
               for (size_t v = 0; v < n; v++) rey_cgltf_accessor_read_float(texcoords, v, part.texcoords[v].data(), 2);
            }
            // each vertex's bones, and how much of each (summing to 1); without them, all of it on the node's bone or the root
            part.joints.resize(n);
            part.weights.resize(n);
            const auto own = boneOf.find(&node);
            const uint16_t fallback = own != boneOf.end() ? (uint16_t)own->second : 0;
            for (size_t v = 0; v < n; v++) {
               std::array<rey_cgltf_uint, 4> j{};
               std::array<float, 4> w{1, 0, 0, 0};
               if (joints && weights) {
                  rey_cgltf_accessor_read_uint(joints, v, j.data(), 4);
                  rey_cgltf_accessor_read_float(weights, v, w.data(), 4);
               }
               float sum = 0;
               for (int k = 0; k < 4; k++) {
                  if (joints && weights) {
                     if (j[k] >= skin->joints_count) return std::unexpected(part.name + " is bound to a joint the skin hasn't");
                     part.joints[v][k] = (uint16_t)boneOf.at(skin->joints[j[k]]);
                  } else {
                     part.joints[v][k] = fallback;
                  }
                  w[k] = std::max(w[k], 0.f);
                  sum += w[k];
               }
               if (sum <= 0) {w = {1, 0, 0, 0}; sum = 1;}
               for (int k = 0; k < 4; k++) part.weights[v][k] = w[k] / sum;
            }
            if (p.indices) {
               part.indices.resize(p.indices->count);
               for (size_t i = 0; i < p.indices->count; i++) {
                  part.indices[i] = (uint32_t)rey_cgltf_accessor_read_index(p.indices, i);
                  if (part.indices[i] >= n) return std::unexpected(part.name + " has an index past its vertices");
               }
            } else {
               part.indices.resize(n);
               for (size_t i = 0; i < n; i++) part.indices[i] = (uint32_t)i;
            }
            model.meshes.push_back(std::move(part));
         }
      }

      // the animations on its bones
      for (size_t ai = 0; ai < data.animations_count; ai++) {
         const rey_cgltf_animation& a = data.animations[ai];
         auto clip = std::make_shared<AnimationClip>();
         clip->name = a.name && *a.name ? a.name : "animation" + std::to_string(ai);
         std::map<size_t, size_t> trackOf;
         for (size_t ci = 0; ci < a.channels_count; ci++) {
            const rey_cgltf_animation_channel& c = a.channels[ci];
            const auto bone = boneOf.find(c.target_node);
            if (bone == boneOf.end() || !c.sampler) continue;
            const auto path = c.target_path;
            if (path != rey_cgltf_animation_path_type_translation && path != rey_cgltf_animation_path_type_rotation && path != rey_cgltf_animation_path_type_scale) continue;
            const std::vector<float> times = readFloats(c.sampler->input);
            const std::vector<float> values = readFloats(c.sampler->output);
            const bool cubic = c.sampler->interpolation == rey_cgltf_interpolation_type_cubic_spline;
            const size_t width = path == rey_cgltf_animation_path_type_rotation ? 4 : 3;
            if (times.empty() || values.size() < times.size() * width * (cubic ? 3 : 1)) {
               return std::unexpected(clip->name + " has a channel with too few values");
            }
            auto [it, added] = trackOf.try_emplace(bone->second, clip->tracks.size());
            if (added) clip->tracks.push_back({bone->second});
            BoneTrack& track = clip->tracks[it->second];
            const Interpolation interpolation = c.sampler->interpolation == rey_cgltf_interpolation_type_step ? Interpolation::STEP : Interpolation::LINEAR;
            // a cubic spline's keys are (in tangent, value, out tangent): the values
            auto at = [&](size_t k){return values.data() + (cubic ? 3 * k + 1 : k) * width;};
            auto fill = [&](auto& keys, auto make){
               keys.times = times;
               keys.interpolation = interpolation;
               keys.values.clear();
               for (size_t k = 0; k < times.size(); k++) keys.values.push_back(make(at(k)));
            };
            if (path == rey_cgltf_animation_path_type_translation) fill(track.translation, [s](const float* f){return V3(f[0], f[1], f[2]) * s;});
            else if (path == rey_cgltf_animation_path_type_rotation) fill(track.rotation, [](const float* f){return Quat{f[0], f[1], f[2], f[3]}.normalized();});
            else fill(track.scale, [](const float* f){return V3(f[0], f[1], f[2]);});
            clip->duration = std::max(clip->duration, times.back());
         }
         model.clips.push_back(std::move(clip));
      }
      return model;
   }

   std::expected<SkinnedModelData, std::string> load(rey_cgltf_result parsed, rey_cgltf_data* raw, const rey_cgltf_options& options, const char* path, const GltfImportOptions& importOptions){
      Data data(raw);
      if (parsed != rey_cgltf_result_success) return std::unexpected(resultName(parsed));
      if (auto r = rey_cgltf_load_buffers(&options, data.get(), path); r != rey_cgltf_result_success) return std::unexpected("buffers: " + resultName(r));
      if (auto r = rey_cgltf_validate(data.get()); r != rey_cgltf_result_success) return std::unexpected(resultName(r));
      return build(*data, importOptions, options, path);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<const AnimationClip> SkinnedModelData::clip(const std::string& name) const {
   for (auto& c : clips) if (c->name == name) return c;
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<SkinnedModelData, std::string> ReyEngine::Animation3D::importGltf(const std::filesystem::path& path, const GltfImportOptions& options) {
   rey_cgltf_options o{};
   rey_cgltf_data* data = nullptr;
   const std::string p = path.string();
   const rey_cgltf_result parsed = rey_cgltf_parse_file(&o, p.c_str(), &data);
   auto result = load(parsed, data, o, p.c_str(), options);
   if (!result) return std::unexpected(p + ": " + result.error());
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<SkinnedModelData, std::string> ReyEngine::Animation3D::importGltf(std::span<const std::byte> file, const GltfImportOptions& options) {
   rey_cgltf_options o{};
   rey_cgltf_data* data = nullptr;
   const rey_cgltf_result parsed = rey_cgltf_parse(&o, file.data(), file.size(), &data);
   return load(parsed, data, o, nullptr, options);
}
