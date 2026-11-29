#version 450
layout(push_constant) uniform Push { float angle; } pc;
layout(location = 0) out vec3 vColor;
const vec2 pos[3] = vec2[](vec2(0.0, -0.65), vec2(0.62, 0.55), vec2(-0.62, 0.55));
const vec3 col[3] = vec3[](vec3(1.0, 0.25, 0.25), vec3(0.25, 1.0, 0.35), vec3(0.3, 0.5, 1.0));
void main() {
  float c = cos(pc.angle), s = sin(pc.angle);
  mat2 rot = mat2(c, -s, s, c);
  gl_Position = vec4(rot * pos[gl_VertexIndex], 0.0, 1.0);
  vColor = col[gl_VertexIndex];
}
