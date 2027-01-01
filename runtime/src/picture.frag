#version 450
// The frame of the game as it is, pixel by pixel: it is not enlarged here.
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(push_constant) uniform Place { ivec2 corner; };  // of the picture, in the image
layout(location = 0) out vec4 color;

void main() { color = texelFetch(picture, ivec2(gl_FragCoord.xy) - corner, 0); }
