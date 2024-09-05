#pragma once
#include <ostream>
#include <cassert>

// 向量模板类，及相关方法
template<typename T, size_t size>
class Vec {
	T data[size];
public:
	Vec() {
		for (size_t i = 0; i < size; i++) {
			data[i] = T(0);
		}
	}
	// 随机访问
	T operator[](const size_t i) const {
		assert(i < size);
		return data[i];
	}
	T& operator[](const size_t i) {
		assert(i < size);
		return data[i];
	}
	// 平方和/长度/归一化
	T norm2() const {
		T sum = 0;
		for (size_t i = 0; i < size; i++) {
			sum += data[i] * data[i];
		}
		return sum;
	}
	T norm() const {
		return std::sqrt(norm2());
	}
	Vec<T, size> normalized() {
		return (*this) / norm();
	}
};

// 二维向量具体化
template<typename T>
class Vec<T, 2> {
public:
	static Vec<T, 2> Zero, One;
	T x, y;
	Vec() : x(0), y(0) {};
	Vec(T _x, T _y) : x(_x), y(_y) {};
	T operator[](const size_t i) const {
		assert(i >= 0 && i < 2);
		return i ? y : x;
	}
	T& operator[](const size_t i) {
		assert(i >= 0 && i < 2);
		return i ? y : x;
	}
	T norm2() {
		return x * x + y * y;
	}
	T norm() {
		return std::sqrt(norm2());
	}
	Vec<T, 2> normalize() {
		return (*this) / norm();
	}
};
template<> Vec<float, 2> Vec<float, 2>::Zero = Vec<float, 2>{ 0, 0 };
template<> Vec<float, 2> Vec<float, 2>::One = Vec<float, 2>{ 1, 1 };

// 三维向量具体化
template<typename T>
class Vec<T, 3> {
public:
	static Vec<T, 3> Zero, One;
	T x, y, z;
	Vec() : x(0), y(0), z(0) {};
	Vec(T _x, T _y, T _z) : x(_x), y(_y), z(_z) {};
	T operator[](const size_t i) const {
		assert(i >= 0 && i < 3);
		return i == 0? x : i == 1? y : z;
	}
	T& operator[](const size_t i) {
		assert(i >= 0 && i < 3);
		return i == 0 ? x : i == 1 ? y : z;
	}
	T norm2() {
		return x * x + y * y + z * z;
	}
	T norm() {
		return std::sqrt(norm2());
	}
	Vec<T, 3> normalize() {
		return (*this) / norm();
	}
};
template<> Vec<float, 3> Vec<float, 3>::Zero = Vec<float, 3>{ 0, 0, 0 };
template<> Vec<float, 3> Vec<float, 3>::One = Vec<float, 3>{ 1, 1, 1 };
// 四维向量具体化
template<typename T>
class Vec<T, 4> {
public:
	static Vec<T, 4> Zero, One;
	T x, y, z, w;
	T& r = x, g = y, b = z, a = w;
	Vec() : x(0), y(0), z(0), w(0) {};
	Vec(T _x, T _y, T _z, T _w = T()) : x(_x), y(_y), z(_z), w(_w) {};
	T operator[](const size_t i) const {
		assert(i >= 0 && i < 4);
		return i == 0 ? x : i == 1 ? y : i == 2 ? z : w;
	}
	T& operator[](const size_t i) {
		assert(i >= 0 && i < 4);
		return i == 0 ? x : i == 1 ? y : i == 2 ? z : w;
	}
	T norm2() {
		return x * x + y * y + z * z + w * w;
	}
	T norm() {
		return std::sqrt(norm2());
	}
	Vec<T, 4> normalize() {
		return (*this) / norm();
	}
};
template<> Vec<float, 4> Vec<float, 4>::Zero = Vec<float, 4>{ 0, 0, 0, 0 };
template<> Vec<float, 4> Vec<float, 4>::One = Vec<float, 4>{ 1, 1, 1, 1 };

// 常数：加减乘除
template <typename T, size_t size>
Vec<T, size> operator+(const T lhs, const Vec<T, size>& rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = rhs[i] + lhs;
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator+(const Vec<T, size>&lhs, const T rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = lhs[i] + rhs;
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator-(const Vec<T, size>& lhs, const T rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = lhs[i] - rhs;
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator*(const T lhs, const Vec<T, size>& rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = lhs * rhs[i];
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator*(const Vec<T, size>& lhs, const T rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = lhs[i] * rhs;
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator/(const Vec<T, size>& lhs, const T rhs) {
	Vec<T, size> res;
	for (size_t i = 0; i < size; i++) {
		res[i] = lhs[i] / rhs;
	}
	return res;
}
// 变量逐元素：加减乘（点乘）/叉乘，赋值
template <typename T, size_t size>
Vec<T, size> operator+(const Vec<T, size>& lhs, const Vec<T, size> rhs) {
	Vec<T, size> res = lhs;
	for (size_t i = 0; i < size; i++) {
		res[i] += rhs[i];
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator-(const Vec<T, size>& lhs, const Vec<T, size> rhs) {
	Vec<T, size> res = lhs;
	for (size_t i = 0; i < size; i++) {
		res[i] -= rhs[i];
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> operator*(const Vec<T, size>& lhs, const Vec<T, size> rhs) {
	Vec<T, size> res = lhs;
	for (size_t i = 0; i < size; i++) {
		res[i] *= rhs[i];
	}
	return res;
}
template <typename T, size_t size>
T dot(const Vec<T, size>& lhs, const Vec<T, size> rhs) {
	T res = 0;
	for (size_t i = 0; i < size; i++) {
		res += lhs[i] * rhs[i];
	}
	return res;
}
template <typename T, size_t size>
Vec<T, size> cross(const Vec<T, size>& lhs, const Vec<T, size>& rhs) {
	Vec<T, size> res{
		lhs[1] * rhs[2] - lhs[2] * rhs[1],
		lhs[2] * rhs[0] - lhs[0] * rhs[2],
		lhs[0] * rhs[1] - lhs[1] * rhs[0]
	};

	return res;
}


// 输出流输出重载
template <typename T, size_t size>
std::ostream& operator<<(std::ostream & out, const Vec<T, size> v) {
	for (size_t i = 0; i < size; i++) {
		out << v[i] << ' ';
	}
}

typedef Vec<int, 2> vec2i;
typedef Vec<float, 2> vec2f;
typedef Vec<int, 3> vec3i;
typedef Vec<float, 3> vec3f;
typedef Vec<int, 4> vec4i;
typedef Vec<float, 4> vec4f;

namespace Color {
	const Vec<float, 4> White{ 1.f, 1.f, 1.f, 1.f };
	const Vec<float, 4> Black{ 0.f, 0.f, 0.f, 1.f };
	const Vec<float, 4> Red{ 1.f, 0.f, 0.f, 1.f };
	const Vec<float, 4> Blue{ 0.f, 0.f, 1.f, 1.f };
	const Vec<float, 4> Green{ 0.f, 1.f, 0.f, 1.f };
}

/*———————————————————————————————————矩阵相关——————————————————————————————————*/
// 矩阵模板类，及相关方法
