#include "models/animationpose.h"

#include <algorithm>
#include <cmath>

AnimationPose::AnimationPose(const Model3D &model) : m_rest(model.nodes)
{
    m_world.resize(m_rest.size());
    m_skin.resize(m_rest.size());
    for (size_t i = 0; i < m_rest.size(); ++i)
        m_inverse.push_back(inverted(model.worldMatrix(int(i))));
}

void AnimationPose::sample(const ModelAnimation &animation, float seconds)
{
    m_pose.nodes = m_rest;
    for (const auto &channel : animation.channels) {
        const auto &times = channel.times;
        const size_t width = channel.path == AnimationPath::Rotation ? 4 : 3;
        if (channel.node < 0 || size_t(channel.node) >= m_rest.size() || times.empty()
            || channel.values.size() != width * times.size())
            continue;
        auto &node = m_pose.nodes[size_t(channel.node)];
        const size_t next = size_t(std::upper_bound(times.begin(), times.end(), seconds) - times.begin());
        const size_t left = next ? next - 1 : 0;
        const size_t right = std::min(next, times.size() - 1);
        const float span = times[right] - times[left];
        const float t = span > 0 ? std::clamp((seconds - times[left]) / span, 0.f, 1.f) : 0.f;
        const float *a = channel.values.data() + left * width;
        const float *b = channel.values.data() + right * width;
        if (width == 4) {
            node.rotation = interpolateRotation(a, b, t);
        } else {
            auto &value = channel.path == AnimationPath::Scale ? node.scale : node.translation;
            for (size_t k = 0; k < 3; ++k)
                value[k] = a[k] + (b[k] - a[k]) * t;
        }
    }
    for (size_t i = 0; i < m_world.size(); ++i) {
        const int parent = m_pose.nodes[i].parent;
        m_world[i] = parent >= 0 && size_t(parent) < i ? multiply(m_world[size_t(parent)], m_pose.localMatrix(int(i)))
                                                      : m_pose.worldMatrix(int(i));
        m_skin[i] = multiply(m_world[i], m_inverse[i]);
    }
}

void AnimationPose::deform(const ModelMesh &mesh, const ModelPrimitive &prim, std::vector<float> &vertices) const
{
    vertices.clear();
    const size_t count = size_t(prim.vertexCount());
    if (prim.weights.size() != count * 4 || prim.joints.size() != count * 4)
        return;
    vertices.resize(count * 8);
    for (size_t i = 0; i < count; ++i) {
        const float *p = prim.positions.data() + i * 3;
        const float up[] = {0, 1, 0};
        const float *n = prim.normals.size() == count * 3 ? prim.normals.data() + i * 3 : up;
        float *out = vertices.data() + i * 8;
        std::fill_n(out, 6, 0.f);
        float total = 0;
        for (size_t k = i * 4; k < i * 4 + 4; ++k) {
            const float w = prim.weights[k];
            if (!(w > 0) || prim.joints[k] >= mesh.joints.size())
                continue;
            const int joint = mesh.joints[prim.joints[k]];
            if (joint < 0 || size_t(joint) >= m_skin.size())
                continue;
            const auto &m = m_skin[size_t(joint)];
            for (int c = 0; c < 3; ++c) {
                out[c] += w * (m[c] * p[0] + m[4 + c] * p[1] + m[8 + c] * p[2] + m[12 + c]);
                out[c + 3] += w * (m[c] * n[0] + m[4 + c] * n[1] + m[8 + c] * n[2]);
            }
            total += w;
        }
        if (!total) {
            std::copy_n(p, 3, out);
            std::copy_n(n, 3, out + 3);
        }
        out[6] = prim.uv0.size() != count * 2 ? 0.f : prim.uv0[i * 2];
        out[7] = prim.uv0.size() != count * 2 ? 0.f : 1.f - prim.uv0[i * 2 + 1];
    }
}
