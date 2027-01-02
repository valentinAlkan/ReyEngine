#include "Resources3D.h"
#include "rlgl.h"
#include <mutex>
#include <cstring>
#include <stdexcept>
#include <algorithm>

using namespace std;
using namespace ReyEngine;

namespace {
   //see ReyTexture::OrphanedTextureCache
   struct OrphanCache3D {
      static OrphanCache3D& instance(){static OrphanCache3D cache; return cache;}
      std::mutex mtx;
      std::vector<Mesh> meshes;
      std::vector<Model> models;
   };
}

/////////////////////////////////////////////////////////////////////////////////////////
void Internal::flushOrphaned3DResources() {
   auto& cache = OrphanCache3D::instance();
   std::scoped_lock lock(cache.mtx);
   for (auto& mesh : cache.meshes) UnloadMesh(mesh);
   for (auto& model : cache.models) UnloadModel(model);
   cache.meshes.clear();
   cache.models.clear();
}

// MeshData's vectors go to the GPU as raylib's flat arrays, so each element must be laid out exactly as those are
static_assert(sizeof(Vec3<float>) == 3 * sizeof(float) && alignof(Vec3<float>) == alignof(float), "Vec3<float> must be three packed floats");
static_assert(sizeof(Vec2<float>) == 2 * sizeof(float) && alignof(Vec2<float>) == alignof(float), "Vec2<float> must be two packed floats");
static_assert(sizeof(ColorRGBA) == 4 && alignof(ColorRGBA) == 1, "ColorRGBA must be four packed bytes");
static_assert(std::is_standard_layout_v<Vec3<float>> && std::is_standard_layout_v<Vec2<float>> && std::is_standard_layout_v<ColorRGBA>);

/////////////////////////////////////////////////////////////////////////////////////////
void MeshData::reserve(size_t vertices) {
   positions.reserve(vertices);
   normals.reserve(vertices);
   colors.reserve(vertices);
}

/////////////////////////////////////////////////////////////////////////////////////////
void MeshData::append(const MeshData& other) {
   if (other.empty()) return;
   if (empty()) {
      *this = other;
      return;
   }
   if (normals.empty() != other.normals.empty() || colors.empty() != other.colors.empty() || texcoords.empty() != other.texcoords.empty()) {
      throw std::invalid_argument("MeshData::append: both must have the same parts filled in");
   }
   positions.insert(positions.end(), other.positions.begin(), other.positions.end());
   normals.insert(normals.end(), other.normals.begin(), other.normals.end());
   colors.insert(colors.end(), other.colors.begin(), other.colors.end());
   texcoords.insert(texcoords.end(), other.texcoords.begin(), other.texcoords.end());
}

/////////////////////////////////////////////////////////////////////////////////////////
Box<float> MeshData::getBoundingBox() const {
   if (positions.empty()) return {};
   Vec3<float> low = positions.front(), high = positions.front();
   for (const auto& p : positions) {
      low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
      high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
   }
   return Box<float>(Pos3<float>(low), Size3<float>(high - low));
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyMesh::ReyMesh(const Mesh& mesh)
: _mesh(mesh)
, _bounds(mesh.vertices ? Box<float>(GetMeshBoundingBox(mesh)) : Box<float>())
{}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::upload(const MeshData& data, bool keepCpuCopy) {
   const size_t n = data.vertexCount();
   auto check = [n](size_t size, const char* part){
      if (size && size != n) throw std::invalid_argument(std::string("ReyMesh::upload: ") + part + " must be empty or one per vertex");
   };
   check(data.normals.size(), "normals");
   check(data.colors.size(), "colors");
   check(data.texcoords.size(), "texcoords");
   if (n % 3) throw std::invalid_argument("ReyMesh::upload: the vertices must come three to a triangle");
   if (n == 0) return std::shared_ptr<ReyMesh>(new ReyMesh(Mesh{}, Box<float>()));

   //raylib frees a mesh's CPU arrays itself (UnloadMesh), so a copy that's kept must be in memory it allocated
   auto array = [keepCpuCopy](const void* source, size_t bytes) -> void* {
      if (!keepCpuCopy || !source) return const_cast<void*>(source);
      void* copy = MemAlloc((unsigned int)bytes);
      std::memcpy(copy, source, bytes);
      return copy;
   };
   const std::vector<Vec2<float>> zeros(data.texcoords.empty() ? n : 0);
   const auto& texcoords = data.texcoords.empty() ? zeros : data.texcoords;
   Mesh mesh = {};
   mesh.vertexCount = (int)n;
   mesh.triangleCount = (int)(n / 3);
   mesh.vertices = (float*)array(data.positions.data(), n * sizeof(Vec3<float>));
   mesh.normals = data.normals.empty() ? nullptr : (float*)array(data.normals.data(), n * sizeof(Vec3<float>));
   mesh.colors = data.colors.empty() ? nullptr : (unsigned char*)array(data.colors.data(), n * sizeof(ColorRGBA));
   mesh.texcoords = (float*)array(texcoords.data(), n * sizeof(Vec2<float>));
   UploadMesh(&mesh, false);
   if (!keepCpuCopy) { //they point into data: forget them, so nothing frees them
      mesh.vertices = mesh.normals = mesh.texcoords = nullptr;
      mesh.colors = nullptr;
   }
   return std::shared_ptr<ReyMesh>(new ReyMesh(mesh, data.getBoundingBox()));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::uploadDynamic(const MeshData& data, size_t capacity) {
   const size_t n = data.vertexCount();
   capacity = std::max({capacity, n, (size_t)3});
   capacity -= capacity % 3;
   // all of it, the room past the data zeros (degenerate: nothing drawn there, and only n are drawn anyway)
   std::vector<Vec3<float>> positions(capacity), normals(capacity);
   std::vector<Vec2<float>> texcoords(capacity);
   std::vector<ColorRGBA> colors(capacity, ColorRGBA(255, 255, 255, 255));
   std::copy(data.positions.begin(), data.positions.end(), positions.begin());
   std::copy(data.normals.begin(), data.normals.end(), normals.begin());
   std::copy(data.texcoords.begin(), data.texcoords.end(), texcoords.begin());
   std::copy(data.colors.begin(), data.colors.end(), colors.begin());
   Mesh mesh = {};
   mesh.vertexCount = (int)capacity;
   mesh.triangleCount = (int)(capacity / 3);
   mesh.vertices = (float*)positions.data();
   mesh.normals = (float*)normals.data();
   mesh.texcoords = (float*)texcoords.data();
   mesh.colors = (unsigned char*)colors.data();
   UploadMesh(&mesh, false); //(not marked dynamic: NVIDIA keeps those in the system's memory, and drawing them, every pass, costs more than sending into these now and then)
   mesh.vertices = mesh.normals = mesh.texcoords = nullptr;
   mesh.colors = nullptr;
   mesh.vertexCount = (int)n; //(what's drawn)
   mesh.triangleCount = (int)(n / 3);
   auto made = std::shared_ptr<ReyMesh>(new ReyMesh(mesh, data.getBoundingBox()));
   made->_capacity = capacity;
   return made;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool ReyMesh::update(const MeshData& data) {
   const size_t n = data.vertexCount();
   if (!_capacity || n > _capacity || n % 3) return false;
   const auto send = [&](int buffer, const void* source, size_t bytes){if (bytes) rlUpdateVertexBuffer(_mesh.vboId[buffer], source, (int)bytes, 0);};
   send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, data.positions.data(), n * sizeof(Vec3<float>));
   // (what the data hasn't, as uploadDynamic fills it in)
   if (data.normals.size() == n) send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, data.normals.data(), n * sizeof(Vec3<float>));
   else {const std::vector<Vec3<float>> none(n); send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, none.data(), n * sizeof(Vec3<float>));}
   if (data.texcoords.size() == n) send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD, data.texcoords.data(), n * sizeof(Vec2<float>));
   else {const std::vector<Vec2<float>> none(n); send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD, none.data(), n * sizeof(Vec2<float>));}
   if (data.colors.size() == n) send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR, data.colors.data(), n * sizeof(ColorRGBA));
   else {const std::vector<ColorRGBA> white(n, ColorRGBA(255, 255, 255, 255)); send(RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR, white.data(), n * sizeof(ColorRGBA));}
   _mesh.vertexCount = (int)n;
   _mesh.triangleCount = (int)(n / 3);
   _bounds = data.getBoundingBox();
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyMesh::~ReyMesh() {
   if (!_mesh.vertexCount && !_mesh.vaoId) return;
   auto& cache = OrphanCache3D::instance();
   std::scoped_lock lock(cache.mtx);
   cache.meshes.push_back(_mesh);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::makeCube(const Size3<float>& size) {
   return make_shared<ReyMesh>(GenMeshCube(size.x, size.y, size.z));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::makeSphere(float radius, int rings, int slices) {
   return make_shared<ReyMesh>(GenMeshSphere(radius, rings, slices));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::makePlane(float width, float length, int resX, int resZ) {
   return make_shared<ReyMesh>(GenMeshPlane(width, length, resX, resZ));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyMesh> ReyMesh::makeCylinder(float radius, float height, int slices) {
   return make_shared<ReyMesh>(GenMeshCylinder(radius, height, slices));
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
ReyMaterial::ReyMaterial()
: _material(LoadMaterialDefault())
{}

/////////////////////////////////////////////////////////////////////////////////////////
ReyMaterial::~ReyMaterial() {
   //the shader and textures are shared, so only the map array belongs to us. (UnloadMaterial would free them too.)
   MemFree(_material.maps);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyMaterial::setTiledTexture(const std::shared_ptr<ReyTexture>& texture, bool sharp) {
   setTexture(texture);
   if (!texture || !*texture) return;
   auto& map = _material.maps[MATERIAL_MAP_DIFFUSE].texture;
   GenTextureMipmaps(&map);
   SetTextureWrap(map, TEXTURE_WRAP_REPEAT);
   if (sharp) {
      rlTextureParameters(map.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
      rlTextureParameters(map.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR);
      return;
   }
   SetTextureFilter(map, TEXTURE_FILTER_TRILINEAR);
   SetTextureFilter(map, TEXTURE_FILTER_ANISOTROPIC_8X);
}

void ReyMaterial::setFinish(float strength, float roughness) {
   auto channel = [](float v){return (unsigned char)(std::clamp(v, 0.f, 1.f) * 255 + 0.5f);};
   _material.maps[MATERIAL_MAP_SPECULAR].color = {channel(strength), channel(roughness), 0, 255};
}

void ReyMaterial::setTexture(const std::shared_ptr<ReyTexture>& texture) {
   _texture = texture;
   _material.maps[MATERIAL_MAP_DIFFUSE].texture = texture ? texture->getTexture() : Texture2D{rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyMaterial::setShader(const std::shared_ptr<ReyShader>& shader) {
   _shader = shader;
   if (shader) {
      _material.shader = shader->getShader();
   } else {
      _material.shader = {rlGetShaderIdDefault(), rlGetShaderLocsDefault()};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<ReyTexture> ReyEngine::bakeTexture(const Size<int>& size, const ColorRGBA& background, const std::function<void()>& draw) {
   if (size.x <= 0 || size.y <= 0) return {};
   RenderTexture2D target = LoadRenderTexture(size.x, size.y);
   if (target.id == 0) return {};
   BeginTextureMode(target);
   ClearBackground(background);
   draw();
   EndTextureMode();
   Image image = LoadImageFromTexture(target.texture);
   UnloadRenderTexture(target);
   if (!image.data) return {};
   ImageFlipVertical(&image); //(a render texture's row 0 is its bottom)
   Texture2D texture = LoadTextureFromImage(image);
   UnloadImage(image);
   if (texture.id == 0) return {};
   GenTextureMipmaps(&texture);
   SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
   SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
   SetTextureFilter(texture, TEXTURE_FILTER_ANISOTROPIC_8X); //(only sets the anisotropy: trilinear stays)
   return make_shared<ReyTexture>(texture);
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
ReyModel::ReyModel(const FileSystem::File& file) {
   if (!file.exists()) {
      Logger::error() << "ReyModel: file does not exist: " << file.abs() << endl;
      return;
   }
   _model = LoadModel(file.canonical().c_str());
   if (!IsModelValid(_model)) Logger::error() << "ReyModel: failed to load " << file.abs() << endl;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyModel::~ReyModel() {
   if (!_model.meshCount && !_model.materialCount) return;
   auto& cache = OrphanCache3D::instance();
   std::scoped_lock lock(cache.mtx);
   cache.models.push_back(_model);
}
