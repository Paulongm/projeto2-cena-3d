struct Matrix {
  vertex: mat4x4<f32>,   // objeto -> mundo (o espaco de iluminacao deste shader e o mundo)
  normal: mat4x4<f32>,   // transposta da inversa de vertex
}
@group(1) @binding(0) var<storage, read> matrix: array<Matrix>;

struct Global {
  projection: mat4x4<f32>,     // mundo -> NDC (projecao * visao)
  light_ambient: vec3<f32>,
  light_diffuse: vec3<f32>,
  light_specular: vec3<f32>,
  light_position: vec4<f32>,   // luz de spot: spos
  camera_position: vec4<f32>,  // posicao da camera no mundo
  spot_direction: vec3<f32>,   // sdir, unitario
  spot_cos_cutoff: f32,        // cos(theta)
  spot_exponent: f32,          // sexp

  // luz adicional: uma luz pontual fixa no mundo
  fill_position: vec4<f32>,
  fill_color: vec3<f32>,
  fill_on: f32,

  // neblina linear
  fog_color: vec3<f32>,
  fog_start: f32,
  fog_end: f32,
  fog_on: f32,

  // plano de corte (ax + by + cz + d = 0): fica o lado em que a equacao e >= 0
  clip_plane: vec4<f32>,
  clip_plane_color: vec4<f32>,
  clip_on: f32,

  // mapa de rugosidade
  bump_strength: f32,
  bump_on: f32,
}
@group(0) @binding(0) var<uniform> global: Global;

struct Material {
  base_color: vec3<f32>,
  opacity: f32,

  specular_color: vec3<f32>,
  shininess: f32,
}
@group(2) @binding(0) var<uniform> material: Material;

// decal: padronagem de cor multiplicada pela cor base; bump: mapa de normais
// no espaco tangente. Todo objeto traz os dois (os sem textura usam uma
// textura branca e uma normal neutra de 1x1).
@group(3) @binding(0) var decal_texture: texture_2d<f32>;
@group(3) @binding(1) var bump_texture: texture_2d<f32>;
@group(3) @binding(2) var tex_sampler: sampler;

struct VertexOutput {
  @builtin(position) clip_position: vec4<f32>,
  @location(0) world: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) tangent: vec3<f32>,
  @location(3) texcoord: vec2<f32>,
}

@vertex
fn vs_main (
  @builtin(instance_index) instance_index: u32,
  @location(0) coord: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) tangent: vec3<f32>,
  @location(3) texcoord: vec2<f32>,
) -> VertexOutput {
  let m = matrix[instance_index];
  var out: VertexOutput;
  let world = m.vertex * vec4<f32>(coord, 1.0);
  out.world = world.xyz;
  out.normal = (m.normal * vec4<f32>(normal, 0.0)).xyz;
  out.tangent = (m.vertex * vec4<f32>(tangent, 0.0)).xyz;
  out.texcoord = texcoord;
  out.clip_position = global.projection * world;
  return out;
}

// As texturas sao carregadas como rgba8unorm-srgb, o que serve para cor
// (decal) mas distorce um mapa de normais, que guarda dados lineares. A
// GPU converteu sRGB -> linear na leitura; aplicar a conversao inversa
// devolve o byte original.
fn srgb_encode (l: vec3<f32>) -> vec3<f32> {
  let lo = l * 12.92;
  let hi = 1.055 * pow(l, vec3<f32>(1.0 / 2.4)) - 0.055;
  return select(hi, lo, l <= vec3<f32>(0.0031308));
}

@fragment
fn fs_main (in: VertexOutput, @builtin(front_facing) front_facing: bool) -> @location(0) vec4<f32> {
  // as amostragens ficam no inicio, antes de qualquer discard/return
  let decal = textureSample(decal_texture, tex_sampler, in.texcoord);
  let bump = srgb_encode(textureSample(bump_texture, tex_sampler, in.texcoord).rgb) * 2.0 - 1.0;

  // plano de corte: descarta o lado negativo; pelo corte aparece o lado de
  // dentro das faces (o pipeline nao descarta faces de tras), pintado com a
  // cor da secao
  if (global.clip_on > 0.5) {
    if (dot(global.clip_plane.xyz, in.world) + global.clip_plane.w < 0.0) {
      discard;
    }
    if (!front_facing) {
      return vec4<f32>(global.clip_plane_color.rgb, 1.0);
    }
  }

  var n = normalize(in.normal);
  if (global.bump_on > 0.5) {
    // base tangente ortonormal (Gram-Schmidt) e normal perturbada
    let t = normalize(in.tangent - n * dot(n, in.tangent));
    let b = cross(n, t);
    n = normalize(n + global.bump_strength * (t * bump.x + b * bump.y));
  }

  let view = normalize(global.camera_position.xyz - in.world);
  let base = material.base_color * decal.rgb;

  var color = base * global.light_ambient;

  // luz de spot: kspot por fragmento (c = -l . sdir, dentro do cone se
  // c >= cos(theta)), multiplicando os termos difuso e especular
  let l1 = normalize(global.light_position.xyz - in.world);
  let c = dot(-l1, normalize(global.spot_direction));
  var kspot = 0.0;
  if (c >= global.spot_cos_cutoff) {
    kspot = select(pow(max(c, 0.0), global.spot_exponent), 1.0, global.spot_exponent == 0.0);
  }
  let ndotl1 = dot(n, l1);
  if (ndotl1 > 0.0 && kspot > 0.0) {
    color += kspot * base * global.light_diffuse * ndotl1;
    let r1 = reflect(-l1, n);
    color += kspot * material.specular_color * global.light_specular * pow(max(0.0, dot(r1, view)), material.shininess);
  }

  // luz adicional: pontual, sem cone
  if (global.fill_on > 0.5) {
    let l2 = normalize(global.fill_position.xyz - in.world);
    let ndotl2 = dot(n, l2);
    if (ndotl2 > 0.0) {
      color += base * global.fill_color * ndotl2;
      let r2 = reflect(-l2, n);
      color += material.specular_color * global.fill_color * pow(max(0.0, dot(r2, view)), material.shininess);
    }
  }

  // neblina: mistura linear com a cor de fundo conforme a distancia a camera
  if (global.fog_on > 0.5) {
    let dist = length(global.camera_position.xyz - in.world);
    let f = clamp((global.fog_end - dist) / (global.fog_end - global.fog_start), 0.0, 1.0);
    color = mix(global.fog_color, color, f);
  }

  return vec4<f32>(color, 1.0);
}
