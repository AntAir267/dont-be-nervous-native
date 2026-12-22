#version 450
// Sprites in the game's 1280x720 space (y down) -> clip space.
layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;
layout(push_constant) uniform Push { vec2 inv_half_size; } pc;
layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 color;

void main()
{
	uv = in_uv;
	color = in_color;
	gl_Position = vec4(in_pos * pc.inv_half_size - 1.0, 0.0, 1.0);
}
