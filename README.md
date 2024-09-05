# rmRenderer

2024.8.27

c++实现的软渲染器（raymond's Renderer），主要参考了[TinyRenderer](https://github.com/ssloy/tinyrenderer/wiki/Lesson-0:-getting-started)课程，以及这个[软渲项目](https://github.com/DrFlower/Hana-SoftwareRenderer)、[这个项目](https://github.com/zauonlok/renderer)，以及一些网上的[资料](https://zhuanlan.zhihu.com/p/399056546)和代码

## 待做

下面为一些待做的项目要点

### 数学库

* **向量模板**（类型 + 维度）

  > 模板类实现

  * 随机访问（返回引用/值）
  * 长度/平方和/归一化
  * 类型转换（自定义类型转换构造函数）

* 向量基本操作运算

  > 函数模板实现

  * 常数左右：加减乘除
  * 逐元素：加/减/乘/除
  * 点乘/叉乘
  * outstream输出控制台/文件

* 二维向量/三维向量/四维向量的**具体化**

  * 

* **矩阵模板**（类型 + 横纵维度）

  * 



### 光栅化流程

* 基础点线算法
  * Bresenham画线算法
  * Bresenham中点画圆法

* MVP变换
  * Model：旋转、平移、缩放矩阵（**罗德里格斯旋转公式**）
  * View：LookAt矩阵推导（Up、ViewDir、Pos）
  * Projective：
    * 正交投影
    * 透视投影
* 三角形像素化过程
  * BoundingBox遍历
* 多边形填充算法
  * 活性边表/种子填充
* 齐次裁剪
  * **边剔除算法**
* 深度测试
* 背面剔除

* 着色器
  * Blinn-Phon着色模型
  * 纹理映射
    * 双线性插值
  * 法线映射
    * **TBN矩阵**
  * 阴影贴图 Shadow-map
* 材质
  * 经典漫反射
  * PBR？？？

### 环绕相机

基于Win32库实现的实时渲染，并接受键盘和鼠标的输入？？

### 环境贴图 

* IBL？？

* RSM： Reflective Shadow Map，反射阴影贴图
* VSM：Variance Shadow Mapping，方差阴影贴图



### Win32

* 静态文字控件相关