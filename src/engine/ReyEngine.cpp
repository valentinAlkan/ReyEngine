#include "ReyEngine.h"
#include "../thirdParty/raylib/src/external/glad.h"
#include "rlgl.h"
#include "raymath.h"
#include <cstring>
#include "ReyEngineDefaultFont.h"

extern "C" void (*glfwGetProcAddress(const char* procname))(void);

using namespace ReyEngine;
using namespace std;

namespace {
   constexpr GLenum REY_GL_LOWER_LEFT = 0x8CA1;
   constexpr GLenum REY_GL_NEGATIVE_ONE_TO_ONE = 0x935E;
   constexpr GLenum REY_GL_ZERO_TO_ONE = 0x935F;
   using ClipControlFn = void (GLAD_API_PTR *)(GLenum, GLenum);

   ClipControlFn loadClipControl() {
      static bool probed = false;
      static ClipControlFn fn = nullptr;
      if (!probed) {
         probed = true;
         fn = reinterpret_cast<ClipControlFn>(glfwGetProcAddress("glClipControl"));
         Logger::info() << "Depth buffer: " << (fn ? "32F Reversed-Z (glClipControl)" : "24-bit standard-Z (glClipControl unavailable)") << endl;
      }
      return fn;
   }
}

bool ReyEngine::Internal::supportsReversedZ() {
   return loadClipControl() != nullptr;
}

void ReyEngine::Internal::setClipControlZeroToOne(bool zeroToOne) {
   if (auto fn = loadClipControl()) {
      fn(REY_GL_LOWER_LEFT, zeroToOne ? REY_GL_ZERO_TO_ONE : REY_GL_NEGATIVE_ONE_TO_ONE);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
ReyTexture::ReyTexture(const Size<int>& size, const ColorRGBA& color) {
   Image blankImage = GenImageColor(size.x, size.y, color);
   *this = blankImage; //load the image as a texture
   UnloadImage(blankImage);
}
/////////////////////////////////////////////////////////////////////////////////////////
ReyTexture::ReyTexture(const FileSystem::File& file){
   loadTexture(file);
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyTexture::ReyTexture(const ReyImage& image) {
   _tex = LoadTextureFromImage(image._image);
   _texLoaded = _tex.id != 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyTexture::ReyTexture(const Texture2D& texture) {
   _tex = texture;
   _texLoaded = _tex.id != 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyTexture::loadTexture(const FileSystem::File &file) {
   _release();
   auto path = file.abs();
   if (!file.exists()){
      Logger::error() << "LoadTexture failure: Texture file " << file.abs() << " does not exist!" << endl;
   }
   _tex = LoadTexture(path.c_str());
   _texLoaded = _tex.id != 0;
}
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
template<> Rect<float> Pos<float>::toRect() const {return {x,y,0,0};}
template<> Rect<double> Pos<double>::toRect() const {return {x,y,0,0};}
template<> Rect<int> Pos<int>::toRect() const {return {x,y,0,0};}
/////////////////////////////////////////////////////////////////////////////////////////
template<> Rect<float> Pos<float>::toRect(const Size<float>& s) const {return {{x, y}, {s}};}
template<> Rect<double> Pos<double>::toRect(const Size<double>& s) const {return {{x, y}, {s}};}
template<> Rect<int> Pos<int>::toRect(const Size<int>& s) const {return {{x, y}, {s}};}
/////////////////////////////////////////////////////////////////////////////////////////
template<> Rect<float> Pos<float>::toCenterRect(const Size<float>& s) const {return {*this-Pos<float>(s/2),{s}};}
template<> Rect<double> Pos<double>::toCenterRect(const Size<double>& s) const {return {*this-Pos<double>(s/2),{s}};}
template<> Rect<int> Pos<int>::toCenterRect(const Size<int>& s) const {return {*this-Pos<int>(s/2),{s}};}
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
WindowSpace<Pos<R_FLOAT>> ReyEngine::getScreenCenter() {
   return {{(float)(GetScreenWidth())/2, (float)(GetScreenHeight())/2}};
}

/////////////////////////////////////////////////////////////////////////////////////////
Size<float> ReyEngine::getScreenSize() {
   return {(float)GetScreenWidth(),(float)GetScreenHeight()};
}

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   /// where to draw text so it lands on whole pixels (a font's glyphs drawn between pixels are smeared over two): the
   /// point it's drawn at, moved by what it's off a pixel once it's where it's going (through the transforms pushed, and
   /// the view's), when those only move things (no turning or scaling, where it can't be helped)
   Vector2 onWholePixel(const ReyEngine::Pos<R_FLOAT>& pos) {
      const Matrix m = MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview());
      const Vector2 at{(float)pos.x, (float)pos.y};
      if (m.m0 != 1 || m.m5 != 1 || m.m1 != 0 || m.m4 != 0) return at;
      const Vector3 screen = Vector3Transform({at.x, at.y, 0}, m);
      return {at.x + std::round(screen.x) - screen.x, at.y + std::round(screen.y) - screen.y};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawText(const std::string &text, const Pos<R_FLOAT>& pos, const ReyEngineFont& font) {
   drawText(text, pos, font, font.color, font.size, font.spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawText(const std::string& text, const Pos<R_FLOAT>& pos, const ReyEngine::ReyEngineFont& font, const ReyEngine::ColorRGBA& color, R_FLOAT size, R_FLOAT spacing) {
   DrawTextPro(font.font, text.c_str(), onWholePixel(pos), {0, 0}, 0, size, spacing, color);
}


/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string& text, const Pos<R_FLOAT>& pos, const ReyEngineFont& font){
   drawTextCentered(text, pos, font, font.color, font.size, font.spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string& text, const Rect<R_FLOAT>& rect, const ReyEngineFont& font){
   drawTextCentered(text, rect.center(), font, font.color, font.size, font.spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string& text, const Rect<R_FLOAT>& rect, const std::shared_ptr<ReyEngineFont>& font){
   drawTextCentered(text, rect.center(), font, font->color, font->size, font->spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextRelative(const std::string& text, const Pos<R_FLOAT>& relPos, const ReyEngineFont& font){
   //draw text relative as a percentage of the screen
   Vec2<R_FLOAT> screenSize = {(float)GetScreenWidth(), (float)GetScreenHeight()};
   auto newX = (float)(screenSize.x * relPos.x / 100.0);
   auto newY = (float)(screenSize.y * relPos.y / 100.0);
   drawText(text, {newX, newY}, font);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawText(const std::string &text, const Pos<R_FLOAT>& pos, const std::shared_ptr<ReyEngineFont>& font) {
   drawText(text, pos, font, font->color, font->size, font->spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawText(const std::string& text, const Pos<R_FLOAT>& pos, const std::shared_ptr<ReyEngineFont>& font, const ColorRGBA& color, R_FLOAT size, R_FLOAT spacing) {
   DrawTextPro(font->font, text.c_str(), onWholePixel(pos), {0, 0}, 0, size, spacing, color);
}


/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string& text, const Pos<R_FLOAT>& pos, const std::shared_ptr<ReyEngineFont>& font){
   drawTextCentered(text, pos, font, font->color, font->size, font->spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string &text, const Pos<float> &pos, const std::shared_ptr<ReyEngineFont>& font, const ColorRGBA &color, float size, float spacing) {
   drawTextCentered(text, pos, *font, color, size, spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextCentered(const std::string &text, const Pos<float> &pos, const ReyEngineFont &font, const ReyEngine::ColorRGBA &color, float size, float spacing) {
   auto textSize = MeasureTextEx(font.font, text.c_str(), size, spacing);
   float newX = (float)pos.x - textSize.x / 2;
   float newY = (float)pos.y - textSize.y / 2;
   drawText(text, {newX, newY}, font, color, size, spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextRelative(const std::string& text, const Pos<R_FLOAT>& relPos, const std::shared_ptr<ReyEngineFont>& font){
   //draw text relative as a percentage of the screen
   Vec2<R_FLOAT> screenSize = {(float)GetScreenWidth(), (float)GetScreenHeight()};
   auto newX = (float)(screenSize.x * relPos.x / 100.0);
   auto newY = (float)(screenSize.y * relPos.y / 100.0);
   drawText(text, {newX, newY}, font);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextRect(const std::string& text, const Pos<R_FLOAT>& p, const std::shared_ptr<ReyEngineFont>& font, const ColorRGBA& rectColor, float rectRoundness){
   //calculate a rect first
   auto rect = measureText(text, font).toRect().embiggen(4);
   drawTextRect(text, rect.setPos(p), font, rectColor, rectRoundness);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTextRect(const std::string& text, const Rect<float>& r, const std::shared_ptr<ReyEngineFont>& font, const ColorRGBA& rectColor, float rectRoundness) {
   if (rectRoundness) {
      drawRectangleRounded(r, rectRoundness, 8, rectColor);
   } else {
      drawRectangle(r, rectColor);
   }
   drawTextCentered(text, r.center(), font);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRectangle(const Rect<R_FLOAT>& r, const ColorRGBA& color) {
   DrawRectangle((int)r.x, (int)r.y, (int)r.width, (int)r.height, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRectangleRounded(const Rect<R_FLOAT>& r, float roundness, int segments, const ColorRGBA& color) {
   DrawRectangleRounded({r.x, r.y, r.width, r.height}, roundness, segments, color);
}


/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRectangleLines(const Rect<R_FLOAT>& r, float lineThick, const ReyEngine::ColorRGBA& color) {
   DrawRectangleLinesEx({r.x, r.y, r.width, r.height}, lineThick, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRectangleRoundedLines(const Rect<R_FLOAT>& r, float roundness, int segments, float lineThick, const ReyEngine::ColorRGBA& color) {
   DrawRectangleRoundedLinesEx({r.x, r.y, r.width, r.height}, roundness, segments, lineThick, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRectangleGradientV(const Rect<R_FLOAT>& rect, const ReyEngine::ColorRGBA& color1, const ReyEngine::ColorRGBA& color2) {
   DrawRectangleGradientV((int)rect.x, (int)rect.y, (int)rect.width, (int)rect.height, color1, color2);
}

void ReyEngine::drawRectangleGradientH(const Rect<R_FLOAT>& rect, const ReyEngine::ColorRGBA& color1, const ReyEngine::ColorRGBA& color2) {
   DrawRectangleGradientH((int)rect.x, (int)rect.y, (int)rect.width, (int)rect.height, color1, color2);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTriangle(Pos<R_FLOAT> a, Pos<R_FLOAT> b, Pos<R_FLOAT> c, const ColorRGBA& color) {
   const R_FLOAT turn = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
   if (turn == 0) return; //in a line: nothing to see
   if (turn > 0) std::swap(b, c); //clockwise on the screen (y runs down): raylib wants counterclockwise
   DrawTriangle((Vector2)a, (Vector2)b, (Vector2)c, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTriangleLines(const Pos<R_FLOAT>& a, const Pos<R_FLOAT>& b, const Pos<R_FLOAT>& c, const ColorRGBA& color) {
   DrawTriangleLines((Vector2)a, (Vector2)b, (Vector2)c, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawCircle(const Circle& circle, const ReyEngine::ColorRGBA &color) {
   DrawCircle((int)circle.center.x, (int)circle.center.y, circle.radius, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRing(const Pos<R_FLOAT>& center, R_FLOAT innerRadius, R_FLOAT outerRadius, const ColorRGBA& color, int segments) {
   DrawRing({center.x, center.y}, innerRadius, outerRadius, 0, 360, segments, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawCircleLines(const Circle& circle, const ReyEngine::ColorRGBA &color) {
   DrawCircleLines((int)circle.center.x, (int)circle.center.y, circle.radius, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawCircleSector(const CircleSector& sector, const ReyEngine::ColorRGBA &color, int segments) {
   DrawCircleSector((Vector2)sector.center, sector.radius, (float)sector.startAngle, (float)sector.endAngle, segments, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawCircleSectorLines(const CircleSector& sector, const ReyEngine::ColorRGBA &color, int segments) {
   DrawCircleSectorLines((Vector2)sector.center, sector.radius, sector.startAngle, sector.endAngle, segments, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawLine(const Line<R_FLOAT>& line, float lineThick, const ReyEngine::ColorRGBA& color) {
   DrawLineEx((Vector2)line.a, (Vector2)line.b, lineThick, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawDashedLine(const Line<R_FLOAT>& l , int dashLength, int blankLength, const ColorRGBA& color){
   auto& startPos = l.a;
   auto& endPos = l.b;
   float lineLength = Vector2Distance(Vector2(startPos), Vector2(endPos));
   auto direction = Vector2Normalize(Vector2Subtract(Vector2(endPos), Vector2(startPos)));

   float remaining = lineLength;
   auto currentPos = Vector2(startPos);

   while (remaining >= (dashLength + blankLength))
   {
      Vector2 dashEnd = Vector2Add(currentPos, Vector2Scale(direction, dashLength));
      DrawLineV(currentPos, dashEnd, color);
      currentPos = Vector2Add(dashEnd, Vector2Scale(direction, blankLength));
      remaining -= (dashLength + blankLength);
   }

   // Draw the last partial dash if any
   if (remaining > 0)
   {
      DrawLineV(currentPos, Vector2(endPos), color);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawDashedRectangleLines(const Rect<float> &r, int dashLen, int blankLen, const ReyEngine::ColorRGBA &color) {
   for (auto& line : r.getLines()){
      drawDashedLine(line, dashLen, blankLen, color);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawArrow(const Line<R_FLOAT>& line, float lineThick, const ReyEngine::ColorRGBA &color, float headSize) {
    DrawLineEx((Vector2)line.a, (Vector2)line.b, lineThick, color);
    static constexpr auto rotation = 25_deg;
    auto _line = line;
    auto pctLine = _line.project(headSize);
    auto headline = pctLine.rotate(pctLine.a, rotation);
    DrawLineEx((Vector2)headline.a, (Vector2)headline.b, lineThick, color);
    headline = pctLine.rotate(pctLine.a, -rotation);
    DrawLineEx((Vector2)headline.a, (Vector2)headline.b, lineThick, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawArrowHead(const Line<R_FLOAT>& line, float lineThick, const ReyEngine::ColorRGBA &color, float headSize) {
//   DrawLineEx((Vector2)line.a, (Vector2)line.b, lineThick, color);
//   static constexpr auto rotation = 25_deg;
//   auto pctLine = line.project(headSize);
//   auto headline = pctLine.rotate(pctLine.a, rotation);
//   DrawLineEx((Vector2)headline.a, (Vector2)headline.b, lineThick, color);
//   headline = pctLine.rotate(pctLine.a, -rotation);
//   DrawLineEx((Vector2)headline.a, (Vector2)headline.b, lineThick, color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawTexture(const ReyTexture& texture, const Rect<R_FLOAT> &source, const Rect<R_FLOAT> &dest, const ReyEngine::ColorRGBA &tint) {
   //Note: this is not y-flipped. That's a renderTexture thing.
   DrawTexturePro(texture.getTexture(), source, dest, {0,0},  0, tint);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRenderTargetRect(const RenderTarget& target, const Rect<R_FLOAT>& src, const Rect<R_FLOAT>& dst, const ColorRGBA& tint){
   // NOTE: Render texture must be y-flipped due to default OpenGL coordinates (left-bottom)
   // NOTE: Using DrawTexturePro() we can easily rotate and scale the part of the texture we draw
   // sourceRec defines the part of the texture we use for drawing
   // destRec defines the rectangle where our texture part will fit (scaling it to fit)
   // origin defines the point of the texture used as reference for rotation and scaling
   // rotation defines the texture rotation (using origin as rotation point)
   // Flip the Y coordinates of the source rectangle
   // NOTE: don't understand the math but it seems to work.  ¯\_(ツ)_/¯
   //src arrives in the target's logical space; convert to texture pixels before anything else,
   //since the y-flip below is measured against the real texture height. Scaling only the source
   //means the destination rect is unchanged - that mismatch is the downsample that antialiases.
   auto newSrc = src;
   const auto scale = target.getRenderScale();
   newSrc.x *= scale; newSrc.y *= scale; newSrc.width *= scale; newSrc.height *= scale;
   newSrc.y = (float)target.getTexture().height - newSrc.y - newSrc.height;
   newSrc.height = -newSrc.height;
   DrawTexturePro(target.getTexture(), newSrc, dst, {0, 0}, 0, tint);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::drawRenderTarget(const RenderTarget& target, const Pos<R_FLOAT>& pos, const ColorRGBA& tint){
   auto rect = pos.toRect(target.getSize());
   drawRenderTargetRect(target, rect, rect, tint);
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   //innermost bound target last; empty means we're drawing straight to the window
   std::vector<float>& renderScaleStack(){
      static std::vector<float> stack;
      return stack;
   }
   float g_defaultRenderScale = 1.0f;
}

/////////////////////////////////////////////////////////////////////////////////////////
float ReyEngine::getCurrentRenderScale(){
   return renderScaleStack().empty() ? 1.0f : renderScaleStack().back();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::pushRenderScale(float scale){
   renderScaleStack().push_back(scale);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::popRenderScale(){
   if (!renderScaleStack().empty()) renderScaleStack().pop_back();
}

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   // Whether what's being drawn to has a stencil, giving it one if it can: its depth buffer becomes one with a stencil too
   // (a stencil of its own beside a float depth buffer isn't something every driver takes).
   bool ensureStencil() {
      const unsigned target = rlGetActiveFramebuffer();
      GLint type = GL_NONE;
      if (target == 0) { //the window's own
         GLint bits = 0;
         glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
         if (type != GL_NONE) glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &bits);
         return bits > 0;
      }
      glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
      if (type != GL_NONE) return true;
      glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
      if (type != GL_RENDERBUFFER) return false;
      GLint depth = 0, width = 0, height = 0, format = 0;
      glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &depth);
      glBindRenderbuffer(GL_RENDERBUFFER, depth);
      glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &width);
      glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &height);
      glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &format);
      glRenderbufferStorage(GL_RENDERBUFFER, format == GL_DEPTH_COMPONENT32F ? GL_DEPTH32F_STENCIL8 : GL_DEPTH24_STENCIL8, width, height);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
      const bool works = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
      if (!works) { //as it was
         glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
         glRenderbufferStorage(GL_RENDERBUFFER, format, width, height);
      }
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      return works;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::ScopeScissor(const Rect<R_FLOAT>& r) {
   push({r, {}});
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::ScopeScissor(const CanvasSpace<Transform2D>& transform2D, const Rect<R_FLOAT>& r) {
   const auto corners = r.transform(transform2D.get().matrix); //in order round it
   push(makeRegion({corners.begin(), corners.end()}));
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::~ScopeScissor() {
   stack().pop_back();
   apply();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScopeScissor::push(Region region) {
   //a region can only ever shrink what's visible, never grow it back
   if (!stack().empty()) region = overlap(region, stack().back());
   _bounds = region.bounds;
   stack().push_back(std::move(region));
   apply();
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::ScopeSuspend::ScopeSuspend() {
   const bool clipping = !stack().empty();
   _suspended.swap(stack());
   if (clipping) apply();
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::ScopeSuspend::~ScopeSuspend() {
   stack().swap(_suspended);
   if (!stack().empty()) apply();
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ScopeScissor::Region>& ScopeScissor::stack() {
   static std::vector<Region> regions;
   return regions;
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::Region ScopeScissor::makeRegion(std::vector<Vec2<R_FLOAT>> corners) {
   if (corners.size() < 3) return {};
   Vec2<R_FLOAT> low = corners[0], high = corners[0];
   for (const auto& c : corners) {
      low = {std::min(low.x, c.x), std::min(low.y, c.y)};
      high = {std::max(high.x, c.x), std::max(high.y, c.y)};
   }
   //upright if each side runs along or down, but for rounding (a quarter turn's sine and cosine aren't quite 0)
   constexpr float STRAIGHT = 0.01f;
   bool upright = true;
   for (size_t i = 0; i < corners.size() && upright; i++) {
      const auto& a = corners[i];
      const auto& b = corners[(i + 1) % corners.size()];
      upright = std::abs(a.x - b.x) < STRAIGHT || std::abs(a.y - b.y) < STRAIGHT;
   }
   if (upright) corners.clear();
   return {{low.x, low.y, high.x - low.x, high.y - low.y}, std::move(corners)};
}

/////////////////////////////////////////////////////////////////////////////////////////
ScopeScissor::Region ScopeScissor::overlap(const Region& a, const Region& b) {
   if (a.corners.empty() && b.corners.empty()) return {a.bounds.intersection(b.bounds), {}};
   const auto cornersOf = [](const Region& region) -> std::vector<Vec2<R_FLOAT>> {
      if (!region.corners.empty()) return region.corners;
      const auto& r = region.bounds;
      if (r.empty()) return {};
      return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
   };
   std::vector<Vec2<R_FLOAT>> kept = cornersOf(a);
   const auto edges = cornersOf(b);
   if (edges.empty()) return {};
   //which way round b goes: a mirrored one goes the other way
   float area = 0;
   for (size_t i = 0; i < edges.size(); i++) {
      const auto& p = edges[i];
      const auto& q = edges[(i + 1) % edges.size()];
      area += p.x * q.y - q.x * p.y;
   }
   const float side = area < 0 ? -1.f : 1.f;
   //a, cut along each of b's sides in turn
   for (size_t i = 0; i < edges.size() && !kept.empty(); i++) {
      const auto& from = edges[i];
      const auto& to = edges[(i + 1) % edges.size()];
      const auto inside = [&](const Vec2<R_FLOAT>& p){return side * ((to.x - from.x) * (p.y - from.y) - (to.y - from.y) * (p.x - from.x));};
      std::vector<Vec2<R_FLOAT>> cut;
      for (size_t j = 0; j < kept.size(); j++) {
         const auto& p = kept[j];
         const auto& q = kept[(j + 1) % kept.size()];
         const float atP = inside(p), atQ = inside(q);
         if (atP >= 0) cut.push_back(p);
         if ((atP > 0 && atQ < 0) || (atP < 0 && atQ > 0)) {
            const float t = atP / (atP - atQ);
            cut.push_back({p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t});
         }
      }
      kept = std::move(cut);
   }
   return makeRegion(std::move(kept));
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScopeScissor::apply() {
   rlDrawRenderBatchActive(); //what's drawn so far was clipped as it was
   glDisable(GL_STENCIL_TEST);
   if (stack().empty()) {
      EndScissorMode();
      return;
   }
   const Region& region = stack().back();
   const Rect<R_FLOAT>& r = region.bounds;
   //regions are in logical coordinates; the scissor box is raw framebuffer pixels, so it has to follow the supersampling
   const auto scale = getCurrentRenderScale();
   if (region.corners.empty()) {
      //the pixels whose middles are in it, as a rectangle drawn there fills
      const int left = (int)std::round(r.x * scale), top = (int)std::round(r.y * scale);
      BeginScissorMode(left, top, (int)std::round((r.x + r.width) * scale) - left, (int)std::round((r.y + r.height) * scale) - top);
      return;
   }
   //turned: every pixel it touches, then the stencil for its shape
   const int left = (int)std::floor(r.x * scale), top = (int)std::floor(r.y * scale);
   BeginScissorMode(left, top, (int)std::ceil((r.x + r.width) * scale) - left, (int)std::ceil((r.y + r.height) * scale) - top);
   if (!ensureStencil()) {
      static bool warned = false;
      if (!warned) Logger::warn() << "No stencil buffer: turned clip regions cut to the box about them" << endl;
      warned = true;
      return;
   }
   GLboolean colors[4];
   glGetBooleanv(GL_COLOR_WRITEMASK, colors);
   const bool culled = glIsEnabled(GL_CULL_FACE), depthTested = glIsEnabled(GL_DEPTH_TEST);
   glDisable(GL_CULL_FACE); //a mirrored region goes round the other way
   glDisable(GL_DEPTH_TEST);
   glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
   glStencilMask(0xFF);
   glClearStencil(0);
   glClear(GL_STENCIL_BUFFER_BIT); //only inside the scissor box
   glEnable(GL_STENCIL_TEST);
   glStencilFunc(GL_ALWAYS, 1, 0xFF);
   glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
   rlPushMatrix();
   rlLoadIdentity(); //the corners are where they're drawn already
   rlBegin(RL_TRIANGLES);
   rlColor4ub(255, 255, 255, 255);
   for (size_t i = 1; i + 1 < region.corners.size(); i++) {
      for (const auto& c : {region.corners[0], region.corners[i], region.corners[i + 1]}) rlVertex2f(c.x, c.y);
   }
   rlEnd();
   rlPopMatrix();
   rlDrawRenderBatchActive();
   glStencilFunc(GL_EQUAL, 1, 0xFF);
   glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
   glColorMask(colors[0], colors[1], colors[2], colors[3]);
   if (culled) glEnable(GL_CULL_FACE);
   if (depthTested) glEnable(GL_DEPTH_TEST);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::RenderTarget::setDefaultRenderScale(float scale){
   g_defaultRenderScale = scale < 1.0f ? 1.0f : scale;
}

/////////////////////////////////////////////////////////////////////////////////////////
float ReyEngine::RenderTarget::getDefaultRenderScale(){
   return g_defaultRenderScale;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::RenderTarget::setRenderScale(float scale){
   auto newScale = scale < 1.0f ? 1.0f : scale;
   if (newScale == _renderScale) return;
   _renderScale = newScale;
   if (_texLoaded) setSize(_size); //reallocate at the new density
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyEngine::RenderTarget::RenderTarget(){
   // make sure you initialize at some point
}

ReyEngine::RenderTarget::RenderTarget(const Size<int>& size) {
   setSize(size);
}
/////////////////////////////////////////////////////////////////////////////////////////
ReyEngine::RenderTarget::~RenderTarget() {
   if (_texLoaded) {
      UnloadRenderTexture(_tex);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::RenderTarget::setSize(const Size<int> &newSize) {
   if (_texLoaded) {
      UnloadRenderTexture(_tex);
   }
   //allocate at the supersampled density; _size stays logical, which is all anyone else sees
   const int pixelW = (int)(newSize.x * _renderScale);
   const int pixelH = (int)(newSize.y * _renderScale);
   _tex = LoadRenderTexture(pixelW, pixelH);
   // Upgrade the FBO depth renderbuffer to 32-bit float when Reversed-Z is available, so 3D canvases get
   // float depth without an extra offscreen pass or blit.
   if (Internal::supportsReversedZ() && _tex.id > 0 && _tex.depth.id > 0 && glIsRenderbuffer(_tex.depth.id)) {
      const unsigned previousFbo = rlGetActiveFramebuffer();
      glBindRenderbuffer(GL_RENDERBUFFER, _tex.depth.id);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, pixelW, pixelH);
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      rlEnableFramebuffer(_tex.id);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
         glBindRenderbuffer(GL_RENDERBUFFER, _tex.depth.id);
         glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, pixelW, pixelH);
         glBindRenderbuffer(GL_RENDERBUFFER, 0);
      }
      rlEnableFramebuffer(previousFbo);
   }
   _texLoaded = true;
   _size = newSize;
   if (_renderScale != 1.0f) {
      //without this the downscaling blit would point-sample one subpixel out of every block and
      //throw the other samples away, which is to say it would do nothing at all
      SetTextureFilter(_tex.texture, TEXTURE_FILTER_BILINEAR);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
struct CharPosResult {
   size_t byteOffset = 0;
   size_t charIndex = 0;
   int codepointByteCount = 0;
   bool found = false;
};

/////////////////////////////////////////////////////////////////////////////////////////
static CharPosResult findCharAtPos(const std::string& s, float posX, const std::shared_ptr<ReyEngineFont>& font) {
   CharPosResult result;
   if (s.empty()) return result;

   float currentX = 0.0f;
   const char* text = s.c_str();

   while (text[result.byteOffset] != '\0') {
      int codepoint = GetCodepoint(&text[result.byteOffset], &result.codepointByteCount);
      int glyphIndex = GetGlyphIndex(font->font, codepoint);
      float charWidth;
      if (font->font.glyphs[glyphIndex].advanceX == 0) {
         charWidth = (float)font->font.recs[glyphIndex].width * font->size / font->font.baseSize;
      } else {
         charWidth = (float)font->font.glyphs[glyphIndex].advanceX * font->size / font->font.baseSize;
      }
      charWidth += font->spacing;
      if (posX < currentX + charWidth) {
         result.found = true;
         return result;
      }
      currentX += charWidth;
      result.byteOffset += result.codepointByteCount;
      result.charIndex++;
   }

   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::string ReyEngine::getCharAt(const std::string& s, const Pos<float>& pos, const std::shared_ptr<ReyEngineFont>& font) {
   auto result = findCharAtPos(s, pos.x, font);
   if (result.found) {
      return s.substr(result.byteOffset, result.codepointByteCount);
   }
   return "";
}

/////////////////////////////////////////////////////////////////////////////////////////
std::string ReyEngine::getSubstrAt(const std::string& s, const Pos<float>& pos, const std::shared_ptr<ReyEngineFont>& font) {
   auto result = findCharAtPos(s, pos.x, font);
   if (result.found) {
      return s.substr(0, result.byteOffset);
   }
   return s;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<size_t> ReyEngine::getCharIndexAt(const std::string& s, const Pos<float>& pos, const std::shared_ptr<ReyEngineFont>& font) {
   auto result = findCharAtPos(s, pos.x, font);
   if (result.found) {
      return result.charIndex;
   }
   return std::nullopt;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<std::pair<size_t, std::string>> ReyEngine::getSubstrInfoAt(const std::string& s, const Pos<float>& pos, const std::shared_ptr<ReyEngineFont>& font) {
   auto result = findCharAtPos(s, pos.x, font);
   if (result.found) {
      return std::make_pair(result.charIndex, s.substr(0, result.byteOffset + result.codepointByteCount));
   }
   return std::nullopt;
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::setWindowSize(ReyEngine::Size<float> size) {
   SetWindowSize(size.x, size.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
Size<float> ReyEngine::getWindowSize() {
   return {(float)GetRenderWidth(), (float)GetRenderHeight()};
}

/////////////////////////////////////////////////////////////////////////////////////////
Pos<float> ReyEngine::getWindowPosition() {
   return GetWindowPosition();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::setWindowPosition(Pos<float> pos) {
   SetWindowPosition((int)pos.x, (int)pos.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::setClipboardText(std::string_view text) {
   SetClipboardText(std::string(text).c_str());
}

/////////////////////////////////////////////////////////////////////////////////////////
std::string ReyEngine::getClipboardText() {
   const char* text = GetClipboardText();
   return text ? text : "";
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::maximizeWindow() {
   //desktop only, only if window resizbale
   MaximizeWindow();
}
/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::minimizeWindow() {
   //desktop only, only if window resizable
   MinimizeWindow();
}

/////////////////////////////////////////////////////////////////////////////////////////
template<> Circle Rect<double>::circumscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, static_cast<float>((R_FLOAT)height/0.70710678118/2.0)};}
template<> Circle Rect<int>::circumscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, static_cast<float>(((R_FLOAT)height)/0.70710678118/2.0)};}
template<> Circle Rect<float>::circumscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, static_cast<float>(((R_FLOAT)height)/0.70710678118/2.0)};}
template<> Circle Rect<double>::inscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, (R_FLOAT)height/2};}
template<> Circle Rect<int>::inscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, (R_FLOAT)height/2};}
template<> Circle Rect<float>::inscribe() const {return {{(R_FLOAT)(x + width / 2), (R_FLOAT)(y+height/2)}, (R_FLOAT)height/2};}
/////////////////////////////////////////////////////////////////////////////////////////
template<> Pos<float> Rect<float>::alignText(const std::string& text, FontAlignment alignment, const ReyEngineFont& font){
   auto textSize = measureText(text.c_str(), font.size);
   float textWidth = textSize.x;
   float textHeight = textSize.y;

   float posX;
   switch (alignment.horizontal) {
      case FontAlignmentHorizontal::LEFT:
         posX = x;
         break;
      case FontAlignmentHorizontal::CENTER:
         posX = x + (width - textWidth) / 2.0f;
         break;
      case FontAlignmentHorizontal::RIGHT:
         posX = x + width - textWidth;
         break;
   }

   float posY;
   switch (alignment.vertical) {
      case FontAlignmentVertical::TOP:
         posY = y;
         break;
      case FontAlignmentVertical::CENTER:
         posY = y + (height - textHeight) / 2.0f;
         break;
      case FontAlignmentVertical::BOTTOM:
         posY = y + height - textHeight;
         break;
   }

   return {posX, posY};
}
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
ReyEngine::ReyEngineFont::ReyEngineFont(const std::string& fontFile, int fontSize){
   const FileSystem::Path fontPath(fontFile);
   if (!fontPath.exists()) {
      //load default font
      if (!fontFile.empty()) {
         // log if a path was passed in but isn't valid
         Logger::error() << "Invalid font file : " << fontPath.str() << endl;
      }
      font = getDefaultFont();
      size = fontSize;
      return;
   }

   fileName = fontPath.exists() ? fontPath.canonical() : fontFile;
   font = LoadFontEx(fontPath.canonical().c_str(), fontSize, nullptr, 0);
   isDefault = false;
   size = fontSize;
}

/////////////////////////////////////////////////////////////////////////////////////////
Font ReyEngineFont::getDefaultFont() {
   static Font font; //only load the default font once
   static bool defaultFontInitialized = false;
   if (!defaultFontInitialized) {
      font = {0};
      font.baseSize = 20;
      font.glyphCount = 95;
      font.glyphPadding = 4;
      // Custom font loading
      // NOTE: Compressed font image data (DEFLATE), it requires DecompressData() function
      int fontDataSize_DefaultFont = 0;
      unsigned char *data = DecompressData(fontData_ReyEngineDefaultFont, COMPRESSED_DATA_SIZE_FONT_DEFAULTFONT,
                                           &fontDataSize_DefaultFont);
      Image imFont = {data, 256, 256, 1, 2};

      // Load texture from image
      font.texture = LoadTextureFromImage(imFont);
      UnloadImage(imFont);  // Uncompressed data can be unloaded from memory

      // Assign glyph recs and info data directly
      // WARNING: This font data must not be unloaded
      font.recs = fontRecs_ReyEngineDefaultFont;
      font.glyphs = fontGlyphs_ReyEngineDefaultFont;
      defaultFontInitialized = true;
   }
   return font;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyEngineFont& ReyEngineFont::operator=(const ReyEngineFont& rhs) {
   if (this == &rhs) return *this;
   release();
   font = rhs.font;
   size = rhs.size;
   spacing = rhs.spacing;
   isDefault = rhs.isDefault;
   color = rhs.color;
   colorDisabled = rhs.colorDisabled;
   fileName = rhs.fileName;
   _users = rhs._users;
   return *this;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyEngineFont& ReyEngineFont::operator=(ReyEngineFont&& rhs) noexcept {
   if (this == &rhs) return *this;
   release();
   font = rhs.font;
   size = rhs.size;
   spacing = rhs.spacing;
   isDefault = rhs.isDefault;
   color = rhs.color;
   colorDisabled = rhs.colorDisabled;
   fileName = std::move(rhs.fileName);
   _users = std::move(rhs._users);
   return *this;
}

/////////////////////////////////////////////////////////////////////////////////////////
ReyEngineFont::~ReyEngineFont() {
   release();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngineFont::release() {
   // once the window's gone, so is the GPU the font's texture was on
   if (!isDefault && _users && _users.use_count() == 1 && IsWindowReady()) UnloadFont(font);
   _users.reset();
}

/////////////////////////////////////////////////////////////////////////////////////////
Size<R_FLOAT> ReyEngineFont::measure(const std::string &text) const {
   return ReyEngine::measureText(text, *this);
}

/////////////////////////////////////////////////////////////////////////////////////////
template <>
UnitVector2 Vec2<R_FLOAT>::direction(const Vec2<float> &dest) const {
   return {dest - *this};
}

/////////////////////////////////////////////////////////////////////////////////////////
CircleSector UnitVector2::toCircleSector(Degrees totalAngle, double radius, const Pos<R_FLOAT> &pos) const {
   const double startAngle = std::fmod(((std::atan2(_x, _y) * 180.0 / M_PI) - (totalAngle.get() / 2) + 360.0),360.0);
   const double tempEndAngle = std::fmod(((std::atan2(_x, _y) * 180.0 / M_PI) + (totalAngle.get() / 2) + 360.0),360.0);
   //wrap around 360
   const double endAngle = tempEndAngle + (tempEndAngle < startAngle ? 360.0 : 0.0);
   return {pos, radius, startAngle, endAngle};
}
