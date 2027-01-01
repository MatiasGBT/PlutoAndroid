#version 450
layout(push_constant) uniform Shape { vec2 a, b; float radius, line, alpha, width; } shape;
layout(location = 0) in vec2 position;
layout(location = 0) out vec4 color;

void main() {
    vec2 along = shape.b - shape.a, from = position - shape.a;
    float t = clamp(dot(from, along) / max(dot(along, along), 1e-6), 0.0, 1.0);
    float edge = length(from - along * t) - shape.radius;
    if (shape.line > 0.0) edge = abs(edge) - shape.line * 0.5;
    color = vec4(vec3(shape.alpha < 0.0 ? 0.0 : 1.0), abs(shape.alpha) * clamp(0.5 - edge, 0.0, 1.0));
}
