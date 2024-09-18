#include "IShader.hpp"

// Gouraud着色器
shader_data_v2f GouraudShader::vertex_shader(shader_data_a2v& data) {
	shader_data_v2f ret;

	ret.world_pos = data.world_pos;
	ret.world_normal = data.world_normal;
	ret.uv = data.uv;
	ret.clip_pos = shader_data->camera_vp_matrix * vec4f(data.world_pos, 1.f);

	return ret;
}

bool GouraudShader::fragment_shader(shader_data_v2f& data, vec4f& color) {
	vec3f view_dir = shader_data->view_pos - data.world_pos;
	float intensity = dot(-shader_data->light_dir, view_dir);
	color = shader_data->light_color * intensity;
	
	return false;
}

// 经典BlinnPhone着色器
shader_data_v2f BlinnPhoneShader::vertex_shader(shader_data_a2v& data) {
	shader_data_v2f ret;

	ret.world_pos = data.world_pos;
	ret.world_normal = data.world_normal;
	ret.uv = data.uv;
	ret.clip_pos = shader_data->camera_vp_matrix * vec4f(data.world_pos, 1.f);

	return ret;
}

bool BlinnPhoneShader::fragment_shader(shader_data_v2f& data, vec4f& color) {
	return false;
}