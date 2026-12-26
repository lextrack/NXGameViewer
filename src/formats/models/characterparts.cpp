#include "models/characterparts.h"
#include "models/bfresreader.h"
#include "models/meshpreview.h"

#include "core/registry.h"
#include "core/simpletable.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>

std::optional<CharacterPart> CharacterPart::fromPath(const QString &path)
{
    static const QRegularExpression pattern(
        R"(^([A-Z]{2})_([a-zA-Z0-9]+)\.bfres(?:\.zst)?$)");
    const QFileInfo info(path);
    const auto match = pattern.match(info.fileName());
    QDir dir = info.absoluteDir();
    if (!match.hasMatch() || dir.dirName() != match.captured(2) || !dir.cdUp()
        || dir.dirName() != match.captured(1) || !dir.cdUp() || dir.dirName() != "Character" || !dir.cdUp())
        return {};
    return CharacterPart{dir, match.captured(1), match.captured(2)};
}

QStringList CharacterPart::animations() const
{
    QStringList paths;
    if (type != "CD" && type != "HD")
        return paths;
    const QDir animation(root.filePath("Animation"));
    for (const auto &suffix : {".bfres.zst", ".bfres"})
        paths << animation.filePath("AF/AF_" + id + suffix);
    if (type == "HD")
        return paths;
    for (const QString &category : {QStringLiteral("AE"), QStringLiteral("AB")}) {
        const QDir folder(animation.filePath(category));
        const QString filter = id + (category == "AE" ? "[FM]" : "[FM][A-Z]");
        for (const auto &name : folder.entryList({filter}, QDir::Dirs | QDir::NoSymLinks | QDir::CaseSensitive)) {
            const QDir profile(folder.filePath(name));
            const auto groups = category == "AE" ? QStringList{"."}
                : profile.entryList({"W*"}, QDir::Dirs | QDir::NoSymLinks);
            for (const auto &group : groups) {
                const QDir dir(profile.filePath(group));
                const QString prefix = category + "_" + name + "_*.bfres";
                for (const auto &file : dir.entryList({prefix, prefix + ".zst"}, QDir::Files | QDir::NoSymLinks)) {
                    paths << dir.absoluteFilePath(file);
                    if (paths.size() >= 256)
                        return paths;
                }
            }
        }
    }
    return paths;
}

namespace {

int headNode(const Model3D &model)
{
    for (size_t i = 0; i < model.nodes.size(); ++i)
        if (model.nodes[i].name == "Jnt_C_Head")
            return int(i);
    return -1;
}

bool attach(Model3D &body, const Model3D &part, bool hair)
{
    const int anchor = headNode(body), head = headNode(part);
    if (anchor < 0 || head < 0 || part.primitives.empty())
        return false;
    const Matrix4 target = body.worldMatrix(anchor);
    if (!hair) {
        const Matrix4 source = part.worldMatrix(head);
        for (int axis = 12; axis < 15; ++axis)
            if (std::abs(source[axis] - target[axis]) > 0.04f)
                return false;
    } else {
        bool overlaps = false;
        for (const auto &primitive : part.primitives)
            for (size_t i = 0; i + 2 < primitive.positions.size(); i += 3)
                if (std::abs(primitive.positions[i] - target[12]) < 0.16f
                    && std::abs(primitive.positions[i + 1] - target[13]) < 0.17f
                    && std::abs(primitive.positions[i + 2] - target[14]) < 0.18f)
                    overlaps = true;
        if (!overlaps)
            return false;
    }

    const int nodeOffset = int(body.nodes.size());
    const int meshOffset = int(body.meshes.size());
    const int materialOffset = int(body.materials.size());
    const int textureOffset = int(body.textures.size());
    auto remap = [&](int node) {
        if (hair || node == head)
            return anchor;
        return node < 0 ? -1 : nodeOffset + node - (node > head);
    };
    if (!hair) {
        for (int i = 0; i < int(part.nodes.size()); ++i) {
            if (i == head)
                continue;
            auto node = part.nodes[size_t(i)];
            node.parent = remap(node.parent);
            body.nodes.push_back(std::move(node));
        }
    }
    for (auto mesh : part.meshes) {
        mesh.node = remap(mesh.node);
        if (hair)
            mesh.joints = {anchor};
        else
            for (int &joint : mesh.joints)
                joint = remap(joint);
        body.meshes.push_back(std::move(mesh));
    }
    for (auto prim : part.primitives) {
        prim.mesh += meshOffset;
        if (prim.material >= 0)
            prim.material += materialOffset;
        if (hair)
            std::fill(prim.joints.begin(), prim.joints.end(), 0);
        body.primitives.push_back(std::move(prim));
    }
    for (auto m : part.materials) {
        for (int *slot : {&m.baseColorTexture, &m.secondaryColorTexture, &m.maskTexture, &m.normalTexture,
                          &m.emissionTexture, &m.roughnessTexture, &m.metallicTexture, &m.occlusionTexture})
            if (*slot >= 0)
                *slot += textureOffset;
        body.materials.push_back(std::move(m));
    }
    body.textures.insert(body.textures.end(), part.textures.begin(), part.textures.end());
    body.embeddedTexture = [first = body.embeddedTexture, second = part.embeddedTexture](const QString &name) {
        auto image = first ? first(name) : nullptr;
        return image || !second ? image : second(name);
    };
    return true;
}

class CharacterTable : public SimpleTable
{
public:
    CharacterTable(const QString &id, std::vector<Row> rows, std::shared_ptr<Model3D> model)
        : SimpleTable(QObject::tr("Character %1").arg(id), {{"part"}, {"model"}}, std::move(rows)),
          m_model(std::move(model))
    {
        setImageMaker([this] { return renderPreview(previewMeshes(*m_model)); });
        setDescription(QObject::tr("Combined character preview. Hair follows the head rigidly."));
    }

    bool hasModel() const override { return true; }
    std::shared_ptr<const Model3D> model() const override { return m_model; }

private:
    std::shared_ptr<Model3D> m_model;
};

}

void CharacterPart::addPreview(Document &doc, const QString &path)
{
    const auto part = fromPath(path);
    if (!part || part->type != "CD" || doc.tables.empty() || !doc.tables.front()->hasModel())
        return;
    auto load = [&](const QString &type) -> std::shared_ptr<const Model3D> {
        const auto stem = QStringLiteral("Character/%1/%2/%1_%2.bfres").arg(type, part->id);
        for (const auto &suffix : {".zst", ""}) {
            const auto file = part->root.filePath(stem + suffix);
            if (!QFileInfo::exists(file))
                continue;
            auto other = FormatRegistry::openWith(BfresReader(), file, nullptr);
            if (other && !other->tables.empty() && other->tables.front()->name() == type + "_" + part->id)
                return other->tables.front()->model();
        }
        return {};
    };
    auto face = load("HD");
    if (!face)
        return;
    auto body = doc.tables.front()->model();
    if (!body || body->primitives.empty())
        return;
    auto model = std::make_shared<Model3D>(*body);
    if (!attach(*model, *face, false))
        return;
    std::vector<SimpleTable::Row> rows{{QObject::tr("Body"), "CD_" + part->id}, {QObject::tr("Head"), "HD_" + part->id}};
    if (auto hair = load("HR"); hair && attach(*model, *hair, true))
        rows.push_back({QObject::tr("Hair"), "HR_" + part->id});
    doc.tables.insert(doc.tables.begin() + 1, std::make_shared<CharacterTable>(part->id, std::move(rows), model));
}
