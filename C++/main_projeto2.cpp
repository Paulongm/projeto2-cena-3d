#include <GLFW/glfw3.h>

#include "wgpucontext.h"
#include "arcball.h"
#include "scene.h"
#include "state.h"
#include "camera3d.h"
#include "phongmaterial.h"
#include "spotlight.h"
#include "texture.h"
#include "sampler.h"
#include "textureset.h"
#include "clipplane.h"
#include "transform.h"
#include "node.h"
#include "cube.h"
#include "sphere.h"
#include "shader.h"
#include "pipeline.h"
#include "renderer.h"
#include "error.h"

#include <cassert>
#include <cstdio>

static WgpuContextPtr ctx;
static RendererPtr renderer;
static ScenePtr scene;
static Camera3DPtr camera;
static ArcballPtr arcball;
static ShaderPtr shader;

// Optional effects, switched with the keyboard: fog, clip plane, second
// light and bump mapping. The flags are plain floats in the shader's
// "global" block, so the scene itself never changes.
static bool fogOn = false, clipOn = false, fillOn = false, bumpOn = false;

static const float GLOBE_YAW = 120.0f;
static const double kClear[3] = {0.78, 0.86, 0.95};   // also the fog color

static void applyEffects ()
{
  shader->SetValue("fog_on", fogOn ? 1.0f : 0.0f);
  shader->SetValue("clip_on", clipOn ? 1.0f : 0.0f);
  shader->SetValue("fill_on", fillOn ? 1.0f : 0.0f);
  shader->SetValue("bump_on", bumpOn ? 1.0f : 0.0f);
  printf("fog[F]=%s  clip[C]=%s  second light[L]=%s  bump[B]=%s\n",
         fogOn ? "on" : "off", clipOn ? "on" : "off", fillOn ? "on" : "off", bumpOn ? "on" : "off");
}

// A cube spans x,z in [-0.5,0.5] and y in [0,1] (base on y=0); a sphere is
// unit radius, centered at the origin. Every object instances one of the
// two shapes through its own Transform.
static NodePtr MakeBox (ShapePtr cube, PhongMaterialPtr material, TextureSetPtr textures,
                        float tx, float ty, float tz, float yaw, float sx, float sy, float sz)
{
  TransformPtr trf = Transform::Make();
  trf->Translate(tx, ty, tz);
  trf->Rotate(yaw, 0.0f, 1.0f, 0.0f);
  trf->Scale(sx, sy, sz);
  return Node::Make(trf, {material, textures}, {cube});
}

static NodePtr MakeBall (ShapePtr sphere, PhongMaterialPtr material, TextureSetPtr textures,
                         float tx, float ty, float tz, float radius)
{
  TransformPtr trf = Transform::Make();
  trf->Translate(tx, ty, tz);
  trf->Scale(radius, radius, radius);
  return Node::Make(trf, {material, textures}, {sphere});
}

static PhongMaterialPtr MakeMaterial (float r, float g, float b, float spec, float shininess)
{
  PhongMaterialPtr m = PhongMaterial::Make(r, g, b);
  m->SetSpecular(spec, spec, spec);
  m->SetShininess(shininess);
  return m;
}

static void initialize (void)
{
  WGPUDevice device = ctx->GetDevice();

  camera = Camera3D::Make(3.5f, 4.3f, 6.1f);
  camera->SetCenter(0.0f, 1.8f, 0.0f);
  arcball = camera->CreateArcball();

  // --- textures. Every object carries a decal (color pattern) and a bump
  // (tangent-space normal map) texture, so one shader/pipeline serves all
  // of them: objects without a pattern get a 1x1 white decal, and objects
  // without relief a 1x1 neutral normal (0.5, 0.5, 1) ---
  TexturePtr decalWhite = Texture::Make(device, "decal_texture", Vec3{1.0f, 1.0f, 1.0f});
  TexturePtr decalSmile = Texture::Make(device, "decal_texture", "../images/smile_face.jpg");
  TexturePtr decalPaper = Texture::Make(device, "decal_texture", "../images/paper.jpg");
  TexturePtr decalEarth = Texture::Make(device, "decal_texture", "../images/earth.jpg");
  TexturePtr bumpFlat = Texture::Make(device, "bump_texture", Vec3{0.5f, 0.5f, 1.0f});
  TexturePtr bumpEarth = Texture::Make(device, "bump_texture", "../images/earth-normal.png");
  TexturePtr bumpGolf = Texture::Make(device, "bump_texture", "../images/golfball.png");
  SamplerPtr sampler = Sampler::Make(device, "tex_sampler");

  TextureSetPtr plain = TextureSet::Make({decalWhite.get(), bumpFlat.get(), sampler.get()});
  TextureSetPtr smile = TextureSet::Make({decalSmile.get(), bumpFlat.get(), sampler.get()});
  TextureSetPtr paper = TextureSet::Make({decalPaper.get(), bumpFlat.get(), sampler.get()});
  TextureSetPtr earth = TextureSet::Make({decalEarth.get(), bumpEarth.get(), sampler.get()});
  TextureSetPtr golf = TextureSet::Make({decalWhite.get(), bumpGolf.get(), sampler.get()});

  // --- materials (linear values: the surface is sRGB) ---
  PhongMaterialPtr woodMat = MakeMaterial(0.50f, 0.27f, 0.10f, 0.15f, 16.0f);
  PhongMaterialPtr legMat = MakeMaterial(0.30f, 0.16f, 0.06f, 0.10f, 16.0f);
  PhongMaterialPtr whiteMat = MakeMaterial(1.0f, 1.0f, 1.0f, 0.35f, 32.0f);
  PhongMaterialPtr globeMat = MakeMaterial(1.0f, 1.0f, 1.0f, 0.60f, 48.0f);
  PhongMaterialPtr golfMat = MakeMaterial(0.90f, 0.90f, 0.90f, 0.80f, 64.0f);
  PhongMaterialPtr redMat = MakeMaterial(0.95f, 0.10f, 0.10f, 0.90f, 64.0f);

  CubePtr cube = Cube::Make(device);
  SpherePtr sphere = Sphere::Make(device);

  const float legHeight = 2.0f, topThickness = 0.25f;
  const float topY = legHeight + topThickness;   // y of the tabletop's upper face

  // table: slab on four legs
  NodePtr tableTop = MakeBox(cube, woodMat, plain, 0.0f, legHeight, 0.0f, 0.0f, 4.0f, topThickness, 3.0f);
  NodePtr leg1 = MakeBox(cube, legMat, plain, -1.75f, 0.0f, -1.25f, 0.0f, 0.25f, legHeight, 0.25f);
  NodePtr leg2 = MakeBox(cube, legMat, plain,  1.75f, 0.0f, -1.25f, 0.0f, 0.25f, legHeight, 0.25f);
  NodePtr leg3 = MakeBox(cube, legMat, plain, -1.75f, 0.0f,  1.25f, 0.0f, 0.25f, legHeight, 0.25f);
  NodePtr leg4 = MakeBox(cube, legMat, plain,  1.75f, 0.0f,  1.25f, 0.0f, 0.25f, legHeight, 0.25f);

  // decal objects: a box with a smiley on every face, and a sheet of paper
  const float boxH = 0.8f;
  TransformPtr boxPlacement = Transform::Make();
  boxPlacement->Translate(0.9f, topY, 0.3f);
  boxPlacement->Rotate(25.0f, 0.0f, 1.0f, 0.0f);
  const float golfR = 0.3f;
  NodePtr smileBox = Node::Make(boxPlacement, {
    MakeBox(cube, whiteMat, smile, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, boxH, 1.0f),
    // golf ball resting on top of the box (bump-mapped dimples)
    MakeBall(sphere, golfMat, golf, 0.0f, boxH + golfR, 0.0f, golfR),
  });
  NodePtr paperSheet = MakeBox(cube, whiteMat, paper, -1.0f, topY, 0.9f, -20.0f, 1.2f, 0.02f, 1.4f);

  // decal + bump object: a globe, with the Earth's relief as a normal map
  TransformPtr globePlacement = Transform::Make();
  globePlacement->Translate(-0.9f, topY + 0.6f, -0.5f);
  globePlacement->Rotate(GLOBE_YAW, 0.0f, 1.0f, 0.0f);   // turns the Americas away, Europe/Africa in view
  globePlacement->Rotate(23.0f, 0.0f, 0.0f, 1.0f);       // axial tilt
  globePlacement->Scale(0.6f, 0.6f, 0.6f);
  NodePtr globe = Node::Make(globePlacement, {globeMat, earth}, {sphere});

  // plain sphere (no decal, no bump)
  NodePtr redBall = MakeBall(sphere, redMat, plain, 1.3f, topY + 0.35f, -0.9f, 0.35f);

  NodePtr table = Node::Make({tableTop, leg1, leg2, leg3, leg4, smileBox, paperSheet, globe, redBall});

  // --- lights. Both live in world coordinates: the shader works in world
  // space (it gets the camera position as a uniform), so they stay put
  // while the arcball moves the camera. ---
  const float spos[3] = {2.5f, 6.5f, 4.5f};
  const float target[3] = {0.0f, 2.6f, 0.0f};
  SpotLightPtr spot = SpotLight::Make(spos[0], spos[1], spos[2],
                                      target[0] - spos[0], target[1] - spos[1], target[2] - spos[2],
                                      28.0f, 12.0f, "world");
  spot->SetAmbient(0.12f, 0.12f, 0.12f);

  shader = Shader::Make(device, "../shaders/proj2/scene.wgsl", spot, "world");
  VertexBufferSpec coordBuf, normalBuf, tangentBuf, texcoordBuf;
  coordBuf.arrayStride = 3 * 4;
  coordBuf.attributes.push_back({std::string("coord"), std::nullopt, WGPUVertexFormat_Float32x3, 0});
  normalBuf.arrayStride = 3 * 4;
  normalBuf.attributes.push_back({std::string("normal"), std::nullopt, WGPUVertexFormat_Float32x3, 0});
  tangentBuf.arrayStride = 3 * 4;
  tangentBuf.attributes.push_back({std::string("tangent"), std::nullopt, WGPUVertexFormat_Float32x3, 0});
  texcoordBuf.arrayStride = 2 * 4;
  texcoordBuf.attributes.push_back({std::string("texcoord"), std::nullopt, WGPUVertexFormat_Float32x2, 0});
  shader->SetVertexBuffers({coordBuf, normalBuf, tangentBuf, texcoordBuf});

  // faces are not culled: with the clip plane on, the inside of the cut
  // objects shows through the opening (and is painted as the cross-section)
  PipelineDesc pdesc;
  WGPUPrimitiveState primitive = {};
  primitive.cullMode = WGPUCullMode_None;
  pdesc.primitive = primitive;
  PipelinePtr pipeline = Pipeline::Make(shader, ctx->GetSurfaceFormat(), pdesc);

  shader->AddMaterial(woodMat.get());
  shader->AddMaterial(legMat.get());
  shader->AddMaterial(whiteMat.get());
  shader->AddMaterial(globeMat.get());
  shader->AddMaterial(golfMat.get());
  shader->AddMaterial(redMat.get());
  shader->AddTextureSet(plain.get());
  shader->AddTextureSet(smile.get());
  shader->AddTextureSet(paper.get());
  shader->AddTextureSet(earth.get());
  shader->AddTextureSet(golf.get());

  // --- effect parameters (the on/off flags are applyEffects) ---
  shader->SetValue("fill_position", Vec4{-3.0f, 4.0f, -1.5f, 1.0f});
  shader->SetValue("fill_color", Vec3{0.45f, 0.55f, 0.90f});
  shader->SetValue("fog_color", Vec3{(float) kClear[0], (float) kClear[1], (float) kClear[2]});
  shader->SetValue("fog_start", 5.0f);
  shader->SetValue("fog_end", 14.0f);
  shader->SetValue("bump_strength", 1.0f);
  // keeps x <= 1.2: removes the two right legs and slices the smiley box
  static ClipPlane clip(shader, -1.0f, 0.0f, 0.0f, 1.2f);
  clip.SetColor(0.85f, 0.35f, 0.10f);
  applyEffects();

  NodePtr root = Node::Make(pipeline, {table});
  scene = Scene::Make(root);
}

static void display ()
{
  WGPUSurfaceTexture surfaceTex = ctx->GetCurrentTexture();
  if (surfaceTex.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
      surfaceTex.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)
    return;
  renderer->Render(surfaceTex.texture, scene, camera);
  ctx->Present();
  wgpuTextureRelease(surfaceTex.texture);
}

static void error (int code, const char* msg)
{
  printf("GLFW error %d: %s\n", code, msg);
  glfwTerminate();
  exit(0);
}

static void keyboard (GLFWwindow* window, int key, int scancode, int action, int mods)
{
  (void) scancode; (void) mods;
  if (action != GLFW_PRESS) return;
  switch (key) {
    case GLFW_KEY_Q: glfwSetWindowShouldClose(window, GLFW_TRUE); return;
    case GLFW_KEY_F: fogOn = !fogOn; break;
    case GLFW_KEY_C: clipOn = !clipOn; break;
    case GLFW_KEY_L: fillOn = !fillOn; break;
    case GLFW_KEY_B: bumpOn = !bumpOn; break;
    default: return;
  }
  applyEffects();
}

static void resize (GLFWwindow* win, int width, int height)
{
  (void) win;
  if (width > 0 && height > 0) ctx->Configure(width, height);
}

// Mouse position in framebuffer pixels, y up (on retina displays the
// window size and the framebuffer size differ)
static void toFramebuffer (GLFWwindow* win, double& x, double& y, int& fbw, int& fbh)
{
  int wnw, wnh;
  glfwGetWindowSize(win, &wnw, &wnh);
  glfwGetFramebufferSize(win, &fbw, &fbh);
  x = x * fbw / wnw;
  y = (wnh - y) * fbh / wnh;
}

static void cursorpos (GLFWwindow* win, double x, double y)
{
  int fbw, fbh;
  toFramebuffer(win, x, y, fbw, fbh);
  arcball->AccumulateMouseMotion((float) x, (float) y, (float) fbw, (float) fbh);
}

// the first position after the button goes down only anchors the drag
static void cursorinit (GLFWwindow* win, double x, double y)
{
  int fbw, fbh;
  toFramebuffer(win, x, y, fbw, fbh);
  arcball->InitMouseMotion((float) x, (float) y);
  glfwSetCursorPosCallback(win, cursorpos);
}

static void mousebutton (GLFWwindow* win, int button, int action, int mods)
{
  (void) button; (void) mods;
  if (action == GLFW_PRESS)
    glfwSetCursorPosCallback(win, cursorinit);
  else
    glfwSetCursorPosCallback(win, nullptr);
}

int main ()
{
  glfwInit();
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
#ifdef __APPLE__
  glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
#endif

  glfwSetErrorCallback(error);

  GLFWwindow* win = glfwCreateWindow(900, 650, "Projeto 2 - Cena 3D", nullptr, nullptr);
  assert(win);
  glfwSetFramebufferSizeCallback(win, resize);
  glfwSetKeyCallback(win, keyboard);
  glfwSetMouseButtonCallback(win, mousebutton);

  int fbw, fbh;
  glfwGetFramebufferSize(win, &fbw, &fbh);
  ctx = WgpuContext::Make(win, fbw, fbh);
  renderer = Renderer::Make(ctx->GetDevice(), true, {kClear[0], kClear[1], kClear[2], 1.0});

  initialize();

  while (!glfwWindowShouldClose(win)) {
    display();
    glfwPollEvents();
  }
  ctx = nullptr;
  glfwDestroyWindow(win);
  glfwTerminate();
  return 0;
}
