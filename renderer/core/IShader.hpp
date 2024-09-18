#pragma once
#include "framebuffer.hpp"
#include "tgaimage.hpp"


struct Material {
	TGAImage* diffuse_map;
	TGAImage* normal_map;
	TGAImage* specular_map;
	vec4f color;			// 不使用贴图时的基础颜色
	vec4f specular;			// 反射光颜色
	Material(TGAImage* _diffuse_map = nullptr, TGAImage* _normal_map = nullptr, 
		TGAImage* _specular_map = nullptr, vec4f _color = vec4f(0.f, 0.f, 0.f, 1.f), vec4f _specular = vec4f(10.f,10.f,10.f,1.f)) :
		diffuse_map(_diffuse_map), normal_map(_normal_map), specular_map(_specular_map), color(_color), specular(_specular) {}
};

// 所有可能用到的渲染数据（需要在传入draw函数前进行初始化）
struct ShaderData {
	Material* material;
	FrameBuffer* buffer;
	FrameBuffer* shadow_map;
	bool shadow_enable;

	vec4f ambient;
	vec3f light_dir;			// world space
	vec4f light_color;
	vec3f view_pos;				// world space

	mat4f model_matrix;
	mat4f model_matrix_invers;
	mat4f view_matrix;
	mat4f projective_matrix;
	mat4f light_view_matrix;
	mat4f camera_vp_matrix;		// perspective * view
};

// vertext着色器输入
struct shader_data_a2v {
	vec3f world_pos;
	vec3f world_normal;
	vec2f uv;
};

// vertext着色器传入fragement着色器数据
struct shader_data_v2f {
	vec4f clip_pos;
	vec3f world_pos;
	vec3f world_normal;
	vec2f uv;
};

class IShader {
public:
	ShaderData* shader_data;
	virtual shader_data_v2f vertex_shader(shader_data_a2v& data) = 0;
	virtual bool fragment_shader(shader_data_v2f& data, vec4f& color) = 0;
};

class GouraudShader : public IShader {
public:
	virtual shader_data_v2f vertex_shader(shader_data_a2v& data) override;
	virtual bool fragment_shader(shader_data_v2f& data, vec4f& color) override;
};

class BlinnPhoneShader : public IShader {
public:
	virtual shader_data_v2f vertex_shader(shader_data_a2v& data) override;
	virtual bool fragment_shader(shader_data_v2f& data, vec4f& color) override;
};

class NormalMapShader : public IShader {
public:
	virtual shader_data_v2f vertex_shader(shader_data_a2v& data) override;
	virtual bool fragment_shader(shader_data_v2f& data, vec4f& color) override;
};

class ShadowShader : public IShader {
public:
	virtual shader_data_v2f vertex_shader(shader_data_a2v& data) override;
	virtual bool fragment_shader(shader_data_v2f& data, vec4f& color) override;
};