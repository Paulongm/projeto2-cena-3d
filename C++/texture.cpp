#include "texture.h"
#include "error.h"
#include <vector>
#include <cstring>
#include <algorithm>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// WebGPU has no glGenerateMipmap: every level of the pyramid is filled by
// the application. Each level here is a 2x2 box-filtered reduction of the
// previous one, built on the CPU and uploaded level by level.
static int MipLevelCount (int width, int height)
{
  int levels = 1;
  for (int n = std::max(width, height); n > 1; n /= 2) levels++;
  return levels;
}

static std::vector<uint8_t> Reduce (const std::vector<uint8_t>& src, int w, int h, int* nw, int* nh)
{
  *nw = std::max(1, w / 2);
  *nh = std::max(1, h / 2);
  std::vector<uint8_t> dst((size_t) *nw * *nh * 4);
  for (int y = 0; y < *nh; y++) {
    for (int x = 0; x < *nw; x++) {
      int x0 = std::min(2 * x, w - 1), x1 = std::min(2 * x + 1, w - 1);
      int y0 = std::min(2 * y, h - 1), y1 = std::min(2 * y + 1, h - 1);
      for (int c = 0; c < 4; c++) {
        int sum = src[((size_t) y0 * w + x0) * 4 + c] + src[((size_t) y0 * w + x1) * 4 + c] +
                  src[((size_t) y1 * w + x0) * 4 + c] + src[((size_t) y1 * w + x1) * 4 + c];
        dst[((size_t) y * *nw + x) * 4 + c] = (uint8_t) ((sum + 2) / 4);
      }
    }
  }
  return dst;
}

Texture::Texture (WGPUDevice device, const std::string& varname, int width, int height, const uint8_t* rgba)
  : m_varname(varname), m_width(width), m_height(height)
{
  int levels = MipLevelCount(width, height);
  WGPUTextureDescriptor texDesc = {};
  texDesc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  texDesc.dimension = WGPUTextureDimension_2D;
  texDesc.size = {(uint32_t) width, (uint32_t) height, 1};
  texDesc.format = WGPUTextureFormat_RGBA8UnormSrgb;
  texDesc.mipLevelCount = (uint32_t) levels;
  texDesc.sampleCount = 1;
  m_tex = wgpuDeviceCreateTexture(device, &texDesc);

  WGPUQueue queue = wgpuDeviceGetQueue(device);
  std::vector<uint8_t> level(rgba, rgba + (size_t) width * height * 4);
  int w = width, h = height;
  for (int l = 0; l < levels; l++) {
    WGPUTexelCopyTextureInfo dst = {};
    dst.texture = m_tex;
    dst.mipLevel = (uint32_t) l;
    WGPUTexelCopyBufferLayout layout = {};
    layout.bytesPerRow = (uint32_t) w * 4;
    layout.rowsPerImage = (uint32_t) h;
    WGPUExtent3D writeSize = {(uint32_t) w, (uint32_t) h, 1};
    wgpuQueueWriteTexture(queue, &dst, level.data(), level.size(), &layout, &writeSize);
    if (l + 1 < levels) {
      int nw, nh;
      level = Reduce(level, w, h, &nw, &nh);
      w = nw;
      h = nh;
    }
  }
  wgpuQueueRelease(queue);

  m_view = wgpuTextureCreateView(m_tex, nullptr);
}

TexturePtr Texture::Make (WGPUDevice device, const std::string& varname, const std::string& filename)
{
  int w, h, channels;
  unsigned char* pixels = stbi_load(filename.c_str(), &w, &h, &channels, 4);
  if (!pixels) Error::Fatal("could not load image: " + filename);
  // sem inverter: a linha 0 da imagem e a linha 0 da textura, ou seja
  // (s,t) = (0,0) e o canto SUPERIOR esquerdo, como manda a convencao da
  // WebGPU. Toda geometria daqui (Disk, Square, Quad, Cube, Sphere) gera
  // t crescendo para baixo, de acordo.
  TexturePtr tex(new Texture(device, varname, w, h, pixels));
  stbi_image_free(pixels);
  return tex;
}

TexturePtr Texture::Make (WGPUDevice device, const std::string& varname, const Vec3& texel)
{
  uint8_t rgba[4] = {(uint8_t) (texel.x * 255), (uint8_t) (texel.y * 255), (uint8_t) (texel.z * 255), 255};
  return TexturePtr(new Texture(device, varname, 1, 1, rgba));
}

TexturePtr Texture::Make (WGPUDevice device, const std::string& varname, const Vec4& texel)
{
  uint8_t rgba[4] = {(uint8_t) (texel.x * 255), (uint8_t) (texel.y * 255), (uint8_t) (texel.z * 255), (uint8_t) (texel.w * 255)};
  return TexturePtr(new Texture(device, varname, 1, 1, rgba));
}

TexturePtr Texture::Make (WGPUDevice device, const std::string& varname, int width, int height)
{
  std::vector<uint8_t> blank((size_t) width * height * 4, 0);
  return TexturePtr(new Texture(device, varname, width, height, blank.data()));
}

Texture::~Texture ()
{
  wgpuTextureViewRelease(m_view);
  wgpuTextureRelease(m_tex);
}

WGPUTexture Texture::GetTexture () const { return m_tex; }
int Texture::GetWidth () const { return m_width; }
int Texture::GetHeight () const { return m_height; }
const std::string& Texture::GetVarName () const { return m_varname; }

WGPUBindGroupEntry Texture::MakeEntry (uint32_t binding) const
{
  WGPUBindGroupEntry entry = {};
  entry.binding = binding;
  entry.textureView = m_view;
  return entry;
}
