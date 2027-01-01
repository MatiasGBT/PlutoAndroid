#version 450
// A quad around one figure. The space is 720 high whatever the size of the image is.
layout(push_constant) uniform Shape { vec2 a, b; float radius, line, alpha, width; } shape;
layout(location = 0) out vec2 position;

void main() {
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    float margin = shape.radius + shape.line + 2.0;
    position = mix(min(shape.a, shape.b) - margin, max(shape.a, shape.b) + margin, corner);
    gl_Position = vec4(position / vec2(shape.width * 0.5, 360.0) - 1.0, 0.0, 1.0);
}
