#pragma once

#include "models/model3d.h"

class AnimationPose
{
public:
    explicit AnimationPose(const Model3D &model);
    void sample(const ModelAnimation &animation, float seconds);
    void deform(const ModelMesh &mesh, const ModelPrimitive &primitive, std::vector<float> &vertices) const;
    const std::vector<Matrix4> &world() const { return m_world; }

private:
    std::vector<ModelNode> m_rest;
    Model3D m_pose;
    std::vector<Matrix4> m_world;
    std::vector<Matrix4> m_inverse;
    std::vector<Matrix4> m_skin;
};
