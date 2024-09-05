#pragma once

#include <vector>
#include "maths.hpp"

class Model {
private:
	std::vector<vec3f> verts_;
	std::vector<std::vector<int> > faces_;
public:
	Model(const char* filename);
	~Model();
	int nverts() const;
	int nfaces() const;
	vec3f vert(int i) const;
	std::vector<int> face(int idx) const;
};