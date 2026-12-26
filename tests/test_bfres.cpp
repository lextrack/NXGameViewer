#include "models/animationsearch.h"
#include "models/animationpose.h"
#include "models/bfresreader.h"
#include "models/characterparts.h"
#include "models/matbreader.h"
#include "models/gltfwriter.h"
#include "core/registry.h"
#include "sample_bfres.h"
#include "sample_switchmeta.h"
#include "models/mcpkreader.h"
#include "archives/compress.h"
#include "textures/texturesearch.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <numbers>

namespace {

std::shared_ptr<const Model3D> modelOf(const Document &doc)
{
    for (const auto &t : doc.tables)
        if (t->hasModel())
            return t->model();
    return nullptr;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QJsonObject glbJson(const QByteArray &glb)
{
    const quint32 length = qFromLittleEndian<quint32>(glb.constData() + 12);
    return QJsonDocument::fromJson(glb.mid(20, length)).object();
}

QByteArray materialBank(bool extended)
{
    samplebfres::Builder w;
    const int parameter = extended ? 104 : 100;
    const int texture = parameter + 48;
    w.reserve(texture + 128 + 20 + (extended ? 36 : 0));
    w.u32(0, extended ? 0x10002 : 0x10001);
    w.u32(4, 1);
    w.magic(8, "Skin");
    w.b.replace(40, 5, "Chara");
    w.magic(56, "Face");
    w.u32(88, 1);
    w.u32(92, 1);
    w.u32(96, 1);
    if (extended)
        w.u32(100, 1);
    w.b.replace(parameter, 20, "BaseColorMultiplier0");
    w.u32(parameter + 32, 3);
    w.f32(parameter + 36, 1.f);
    w.f32(parameter + 40, 0.5f);
    w.f32(parameter + 44, 0.25f);
    w.u32(texture, 0xee205ba5);
    w.b.replace(texture + 4, 7, "tex_Alb");
    w.magic(texture + 128, "mode");
    w.u32(texture + 144, 2);
    if (extended)
        w.magic(texture + 148, "flag");
    return w.b;
}

bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-4f;
}

}

class TestBfres : public QObject
{
    Q_OBJECT

private slots:
    void readsMaterialBanks()
    {
        FormatRegistry registry;
        for (bool extended : {false, true}) {
            const auto bytes = materialBank(extended);
            auto doc = registry.openBytes(bytes, "asset.matb", nullptr, nullptr);
            QVERIFY(doc);
            QCOMPARE(doc->tables.size(), size_t(3));
            QCOMPARE(doc->tables[1]->text(0, 2, DisplayMode::Auto), QString("tex_Alb"));
            QCOMPARE(doc->tables[2]->rowCount(), extended ? 3 : 2);
            QCOMPARE(doc->tables[2]->text(0, 2, DisplayMode::Auto), QString("1, 0.5, 0.25"));
            QVERIFY(!MatbReader().readBytes(bytes.chopped(1), "asset.matb", nullptr));
        }
    }

    void combinesMatchingCharacterParts()
    {
        QTemporaryDir dir;
        QDir root(dir.path());
        for (const QString &part : QStringList{"CD", "HD", "HR"}) {
            const QString folder = "Character/" + part + "/037";
            QVERIFY(root.mkpath(folder));
            const auto data = samplebfres::make(false, true, {}, (part + "_037").toUtf8(), "Jnt_C_Head");
            QVERIFY(writeFile(root.filePath(folder + "/" + part + "_037.bfres"), data));
        }
        const QString path = root.filePath("Character/CD/037/CD_037.bfres");
        auto doc = BfresReader().read(path, nullptr);
        QVERIFY(doc);
        CharacterPart::addPreview(*doc, path);
        QCOMPARE(doc->tables.front()->model()->meshes.size(), size_t(1));
        const auto model = doc->tables.at(1)->model();
        QVERIFY(model);
        QCOMPARE(model->meshes.size(), size_t(3));
        QCOMPARE(model->materials.size(), size_t(3));
        QCOMPARE(model->primitives.back().material, 2);
        QCOMPARE(model->meshes.back().joints, std::vector<int>{1});
        QCOMPARE(model->sourcePath, path);
    }

    void findsCharacterFilesOnDisk()
    {
        QTemporaryDir dir;
        QDir root(dir.path());
        QVERIFY(root.mkpath("Character/CD/037"));
        QVERIFY(root.mkpath("Animation/AE/037F"));
        QVERIFY(root.mkpath("Animation/AE/038F"));
        const QString stem = root.filePath("Character/CD/037/CD_037");
        const auto packed = compressZstd(samplebfres::make(false, true, "tex_Nrm"), 3, false, nullptr);
        const auto bank = compressZstd(materialBank(true), 3, false, nullptr);
        QVERIFY(packed && bank);
        const QString path = stem + ".bfres.zst";
        QVERIFY(writeFile(path, *packed));
        QVERIFY(writeFile(stem + ".matb.zst", *bank));
        QVERIFY(writeFile(root.filePath("Animation/AE/037F/AE_037F_Idle.bfres"), samplebfres::make()));
        QVERIFY(writeFile(root.filePath("Animation/AE/038F/AE_038F_Idle.bfres"), samplebfres::make()));
        FormatRegistry registry;
        auto doc = registry.open(path, nullptr, nullptr);
        QVERIFY(doc);
        auto model = modelOf(*doc);
        QVERIFY(model);
        QCOMPARE(model->sourcePath, path);
        const auto &m = model->materials.front();
        QVERIFY(m.tintBaseColor && m.baseColorTexture >= 0);
        QCOMPARE(model->textures.at(size_t(m.baseColorTexture)).name, QString("tex_Alb"));
        const auto clips = findAnimationFiles(path, *model);
        QCOMPARE(clips.size(), size_t(1));
        QVERIFY(clips.front().path.endsWith("AE_037F_Idle.bfres"));
        const auto memory = registry.openBytes(*packed, path, nullptr, nullptr);
        QVERIFY(memory && modelOf(*memory));
        QVERIFY(!modelOf(*memory)->materials.front().tintBaseColor);
    }

    void meshPackagePreviewUsesNamedCompanion()
    {
        QTemporaryDir dir;
        const QString base = dir.filePath("test.bfres.");
        QString error;
        QVERIFY(writeFile(base + "mc", samplemeta::mcpk()));
        const auto doc = McpkReader().read(base + "mc", &error);
        QVERIFY(doc);
        McpkReader::addPreview(*doc, base + "mc");
        QVERIFY(!modelOf(*doc));
        const auto packed = compressZstd(samplebfres::make(), 3, false, &error);
        QVERIFY(packed && writeFile(base + "zs", *packed));
        McpkReader::addPreview(*doc, base + "mc");
        QVERIFY(modelOf(*doc));
        QVERIFY(doc->tables.back()->description().contains("test.bfres.zs"));
        QCOMPARE(modelOf(*doc)->sourcePath, base + "zs");
    }

    void readsTheModelAndItsTables()
    {
        QString error;
        const auto doc = BfresReader().readBytes(samplebfres::make(), "sample.bfres", &error);
        QVERIFY2(doc, qPrintable(error));
        QStringList names;
        for (const auto &t : doc->tables)
            names << t->name();
        QCOMPARE(names, (QStringList{"Body", "Skeletal animations", "Materials", "tex_Alb"}));
        QVERIFY(doc->tables.front()->hasImage());
    }

    void placesRigidVerticesWithTheirBone()
    {
        const auto doc = BfresReader().readBytes(samplebfres::make(), "sample.bfres", nullptr);
        QVERIFY(doc);
        const auto model = modelOf(*doc);
        QVERIFY(model);
        QCOMPARE(model->nodes.size(), size_t(2));
        QCOMPARE(model->nodes[1].parent, 0);
        QVERIFY(near(model->nodes[1].rotation[2], float(std::sin(std::numbers::pi / 4))));
        QCOMPARE(model->primitives.size(), size_t(1));
        const ModelPrimitive &p = model->primitives[0];
        QCOMPARE(p.indices, (std::vector<quint32>{0, 1, 2}));
        QVERIFY(near(p.positions[3], 0) && near(p.positions[4], 2) && near(p.positions[5], 0));
        QVERIFY(near(p.positions[6], -1) && near(p.positions[7], 1));
        QCOMPARE(model->meshes[0].joints, std::vector<int>{1});
        QCOMPARE(p.weights[0], 1.f);
        QVERIFY(near(p.uv0[1], 1) && near(p.uv0[5], 0));
    }

    void picksTexturesBySamplerName()
    {
        const auto doc = BfresReader().readBytes(samplebfres::make(), "sample.bfres", nullptr);
        const auto model = modelOf(*doc);
        QVERIFY(model);
        const ModelMaterial &m = model->materials.at(0);
        QCOMPARE(model->textures.at(size_t(m.baseColorTexture)).name, QString("tex_Alb"));
        QCOMPARE(model->textures.at(size_t(m.normalTexture)).name, QString("tex_Nrm"));
        QCOMPARE(model->textures.at(size_t(m.normalTexture)).wrapU, 2);
        QCOMPARE(model->textures.at(size_t(m.normalTexture)).wrapV, 1);
    }

    void neverUsesADataTextureAsColour()
    {
        const auto mix = modelOf(*BfresReader().readBytes(samplebfres::make(false, false, "glass_Mix"), "a.bfres", nullptr));
        QVERIFY(mix);
        QCOMPARE(mix->materials.at(0).baseColorTexture, -1);
        const auto plain = modelOf(*BfresReader().readBytes(samplebfres::make(false, false, "wood"), "b.bfres", nullptr));
        QVERIFY(plain);
        QCOMPARE(plain->textures.at(size_t(plain->materials.at(0).baseColorTexture)).name, QString("wood"));
    }

    void usesEmbeddedTextures()
    {
        const auto doc = BfresReader().readBytes(samplebfres::make(), "sample.bfres", nullptr);
        const auto model = modelOf(*doc);
        QVERIFY(model && model->embeddedTexture);
        FormatRegistry registry;
        QStringList missing;
        const auto images = loadModelTextures(*model, registry, &missing);
        const int albedo = model->materials.at(0).baseColorTexture;
        QVERIFY(images.at(size_t(albedo)));
        QCOMPARE(images[size_t(albedo)]->width, 8);
        QCOMPARE(uchar(images[size_t(albedo)]->rgba[0]), uchar(200));
        QCOMPARE(missing, QStringList{"tex_Nrm"});
    }

    void resolvesSurfaceTextures()
    {
        for (const QByteArray &suffix : {QByteArray("_Rgh"), QByteArray("_Mtl"), QByteArray("_AO")}) {
            const auto doc = BfresReader().readBytes(samplebfres::make(false, false, "cloth" + suffix), {}, nullptr);
            QVERIFY(doc);
            const auto model = modelOf(*doc);
            QVERIFY(model);
            const auto &m = model->materials.front();
            QCOMPARE(m.baseColorTexture, -1);
            const int index = suffix == "_AO" ? m.occlusionTexture : suffix == "_Mtl" ? m.metallicTexture : m.roughnessTexture;
            QVERIFY(index >= 0);
            QCOMPARE(model->textures.at(size_t(index)).name, QString::fromLatin1("cloth" + suffix));
        }
    }

    void exportsSurfaceMaps()
    {
        const auto doc = BfresReader().readBytes(samplebfres::make(), {}, nullptr);
        Model3D model = *modelOf(*doc);
        auto &m = model.materials.front();
        m.normalTexture = m.baseColorTexture = -1;
        m.metallicTexture = 0;
        m.roughnessTexture = 1;
        m.occlusionTexture = 0;
        m.emissionTexture = 1;
        model.textures[1].wrapV = 0;
        auto pixel = [](char value) {
            return std::make_shared<Image>(Image{1, 1, QByteArray(4, value)});
        };
        const auto glb = writeGlb(model, {pixel(56), pixel(97)});
        const auto material = glbJson(glb)["materials"].toArray().first().toObject();
        const auto pbr = material["pbrMetallicRoughness"].toObject();
        QCOMPARE(pbr["metallicFactor"].toDouble(), 1.0);
        QVERIFY(pbr.contains("metallicRoughnessTexture"));
        QVERIFY(material.contains("occlusionTexture"));
        QVERIFY(material.contains("emissiveTexture"));
        QVERIFY(glb.contains(encodePng({1, 1, QByteArray::fromHex("ff6138ff")})));
    }

    void animatesMixedRotationTracks()
    {
        auto data = samplebfres::makeV10();
        auto ptr = [&](qsizetype at) { return qsizetype(qFromLittleEndian<quint64>(data.constData() + at)); };
        const auto clip = ptr(0x58);
        const auto bone = ptr(clip + 0x28);
        const auto curve = ptr(bone + 8);
        qToLittleEndian<quint32>(0x2200, data.data() + clip + 4);
        const auto model = modelOf(*BfresReader().readBytes(data, {}, nullptr));
        auto rotation = [&](const QByteArray &bytes) {
            const auto anim = BfresReader::readSkeletalClip(bytes, "Swing", *model);
            if (anim)
                for (const auto &c : anim->channels)
                    if (c.path == AnimationPath::Rotation)
                        return c.values;
            return std::vector<float>{};
        };
        const auto angles = rotation(data);
        QCOMPARE(angles.size(), size_t(4404));
        QVERIFY(near(angles[4402], std::sqrt(0.5f)));
        qToLittleEndian<quint32>(0x101038, data.data() + bone + 0x28);
        qToLittleEndian<quint16>(0x4081, data.data() + curve + 16);
        qToLittleEndian<quint32>(0x20, data.data() + curve + 20);
        qToLittleEndian<quint64>(quint64(data.size()), data.data() + curve + 8);
        data += QByteArray::fromHex("0000000000000000000000000000803f00000000000000000000803f00000000");
        const auto quats = rotation(data);
        QCOMPARE(quats.size(), size_t(4404));
        QVERIFY(near(quats[2202], std::sqrt(0.5f)));
        QVERIFY(near(quats[2203], std::sqrt(0.5f)));
        QVERIFY(near(quats[4402], 1.f));
    }

    void samplesSkinnedVerticesWithoutChangingRestPose()
    {
        Model3D model;
        model.nodes.resize(2);
        model.nodes[1].parent = 0;
        model.nodes[1].translation = {1, 0, 0};
        ModelAnimation clip;
        clip.channels.push_back({0, AnimationPath::Translation, {0, 1}, {0, 0, 0, 0, 2, 0}});
        clip.channels.push_back({1, AnimationPath::Rotation, {0, 1}, {0, 0, 0, 1, 0, 0, 1, 0}});
        ModelMesh mesh;
        mesh.joints = {1};
        ModelPrimitive prim;
        prim.positions = {2, 0, 0};
        prim.normals = {1, 0, 0};
        prim.weights = {1, 0, 0, 0};
        prim.joints = {0, 0, 0, 0};
        AnimationPose pose(model);
        std::vector<float> out;
        pose.sample(clip, 0.5f);
        pose.deform(mesh, prim, out);
        QCOMPARE(out.size(), size_t(8));
        QVERIFY(near(out[0], 1) && near(out[1], 2));
        QVERIFY(near(out[3], 0) && near(out[4], 1));
        pose.sample(clip, 0);
        pose.deform(mesh, prim, out);
        QVERIFY(near(out[0], 2) && near(out[1], 0));
        QCOMPARE(model.nodes[0].translation[1], 0.f);
    }

    void listsSkeletalClips()
    {
        const std::vector<BfresClip> clips = BfresReader::skeletalClips(samplebfres::make());
        QCOMPARE(clips.size(), size_t(1));
        QCOMPARE(clips[0].name, QString("Wave"));
        QCOMPARE(clips[0].frames, 10);
        QVERIFY(clips[0].loop);
        QCOMPARE(clips[0].bones, (QStringList{"Arm", "Tail"}));
        QCOMPARE(clips[0].animatedBones, QStringList{"Arm"});
    }

    void samplesAnimationCurves()
    {
        const QByteArray data = samplebfres::make();
        const auto model = modelOf(*BfresReader().readBytes(data, "sample.bfres", nullptr));
        QString error;
        const auto animation = BfresReader::readSkeletalClip(data, "Wave", *model, &error);
        QVERIFY2(animation, qPrintable(error));
        const AnimationChannel *rotation = nullptr;
        for (const AnimationChannel &c : animation->channels) {
            QCOMPARE(c.node, 1);
            if (c.path == AnimationPath::Rotation)
                rotation = &c;
        }
        QVERIFY(rotation);
        QCOMPARE(rotation->times.size(), size_t(11));
        QVERIFY(near(rotation->times[5], 5.f / 30.f));
        QVERIFY(near(rotation->values[5 * 4 + 2], float(std::sin(std::numbers::pi / 8))));
        QVERIFY(near(rotation->values[10 * 4 + 2], float(std::sin(std::numbers::pi / 4))));
        QVERIFY(!BfresReader::readSkeletalClip(data, "Missing", *model, &error));
    }

    void readsVersion10Files()
    {
        const QByteArray data = samplebfres::makeV10();
        QString error;
        const auto doc = BfresReader().readBytes(data, "sample10.bfres", &error);
        QVERIFY2(doc, qPrintable(error));
        const auto model = modelOf(*doc);
        QVERIFY(model);
        QCOMPARE(model->nodes.size(), size_t(2));
        QCOMPARE(model->nodes[1].name, QString("Arm"));
        QCOMPARE(model->nodes[1].parent, 0);
        QVERIFY(near(model->nodes[1].translation[1], 1));
        QCOMPARE(model->primitives.size(), size_t(1));
        const ModelPrimitive &p = model->primitives.front();
        QCOMPARE(p.vertexCount(), qsizetype(3));
        QVERIFY(near(p.positions[3], 1));
        QVERIFY(near(p.uv0[0], 0.25f));
        QVERIFY(near(p.uv0[1], 0.5f));
        QCOMPARE(p.indices, (std::vector<quint32>{0, 1, 2}));
        QVERIFY(p.material >= 0);
        const ModelMaterial &m = model->materials[size_t(p.material)];
        QCOMPARE(m.name, QString("Skin"));
        QVERIFY(m.baseColorTexture >= 0);
        QCOMPARE(model->textures[size_t(m.baseColorTexture)].name, QString("tex_Alb"));

        const auto animation = BfresReader::readSkeletalClip(data, "Swing", *model, &error);
        QVERIFY2(animation, qPrintable(error));
        const AnimationChannel *rotation = nullptr;
        for (const AnimationChannel &c : animation->channels)
            if (c.path == AnimationPath::Rotation)
                rotation = &c;
        QVERIFY(rotation);
        QCOMPARE(rotation->times.size(), size_t(1101));
        auto zAt = [&](int frame) { return rotation->values[size_t(frame) * 4 + 2]; };
        QVERIFY(near(zAt(0), 0));
        QVERIFY(near(zAt(550), float(std::sin(std::numbers::pi / 8))));
        QVERIFY(near(zAt(275), float(std::sin(std::numbers::pi / 2 * 0.15625 / 2))));
        QVERIFY(near(zAt(1100), float(std::sin(std::numbers::pi / 4))));
    }

    void listsOtherAnimationsAndEmbeddedFiles()
    {
        const QByteArray data = samplebfres::makeV10Extras();
        QString error;
        const auto doc = BfresReader().readBytes(data, "camera.bfres", &error);
        QVERIFY2(doc, qPrintable(error));
        QCOMPARE(doc->tables.size(), size_t(2));
        const Table &anims = *doc->tables[0];
        QCOMPARE(anims.rowCount(), 3);
        QCOMPARE(anims.text(0, 0, DisplayMode::Auto), QString("Blink"));
        QCOMPARE(anims.text(0, 2, DisplayMode::Auto), QString("750"));
        QCOMPARE(anims.text(0, 3, DisplayMode::Auto), QString("no"));
        QCOMPARE(anims.text(1, 0, DisplayMode::Auto), QString("Glow"));
        QCOMPARE(anims.text(1, 3, DisplayMode::Auto), QString("yes"));
        QCOMPARE(anims.text(2, 0, DisplayMode::Auto), QString("Hide"));
        const auto archive = doc->tables[1]->archive();
        QVERIFY(archive);
        QCOMPARE(archive->entries.size(), size_t(2));
        QCOMPARE(archive->entries[0].name, QString("Default.recb"));
        QCOMPARE(archive->entryData(0), QByteArray("camera preset"));
        QCOMPARE(archive->entries[1].name, QString("View01.bntx"));
        QCOMPARE(archive->entryData(1), QByteArray("BNTX\0\0\0\0", 8));
    }

    void registryPrefersBfresOverEmbeddedTextures()
    {
        FormatRegistry registry;
        const FormatReader *used = nullptr;
        QString error;
        const auto doc = registry.openBytes(samplebfres::make(), "output.bfres", &used, &error);
        QVERIFY2(doc, qPrintable(error));
        QCOMPARE(used->name(), BfresReader().name());
    }

    void rejectsDamagedAndUnsupportedFiles()
    {
        const QByteArray data = samplebfres::make();
        for (qsizetype size = 0x10; size < data.size(); size += 37) {
            QString error;
            const auto doc = BfresReader().readBytes(data.left(size), "cut.bfres", &error);
            if (doc)
                for (const auto &t : doc->tables)
                    if (t->hasModel())
                        t->model();
        }
        QByteArray bigEndian = data;
        bigEndian[0x0C] = char(0xFE);
        bigEndian[0x0D] = char(0xFF);
        QString error;
        QVERIFY(!BfresReader().readBytes(bigEndian, "wiiu.bfres", &error));
        QVERIFY(error.contains("Wii U"));
        QByteArray newer = data;
        newer[0x0A] = 11;
        QVERIFY(!BfresReader().readBytes(newer, "new.bfres", &error));
        QVERIFY(error.contains("11.0.0"));
    }

    void findsClipsInOtherFilesAndExportsThem()
    {
        QTemporaryDir dir;
        const QString modelPath = dir.filePath("Body.bfres");
        QVERIFY(writeFile(modelPath, samplebfres::make(false, true)));
        QVERIFY(writeFile(dir.filePath("BodyAnim.bfres"), samplebfres::make(true, false)));
        QVERIFY(writeFile(dir.filePath("Unrelated.bfres"), samplebfres::make(true, false)));
        const auto doc = BfresReader().read(modelPath, nullptr);
        QVERIFY(doc);
        const auto model = modelOf(*doc);
        QVERIFY(model);
        const std::vector<AnimationFile> found = findAnimationFiles(modelPath, *model);
        QCOMPARE(found.size(), size_t(1));
        QCOMPARE(found[0].clip, QString("Wave"));
        QCOMPARE(found[0].name, QString("Wave — BodyAnim"));
        QCOMPARE(found[0].matchedBones, 1);
        QCOMPARE(found[0].frames, 10);

        QStringList problems;
        const auto animations = loadAnimations(found, *model, &problems);
        QCOMPARE(animations.size(), size_t(1));
        QVERIFY(problems.isEmpty());
        const QJsonObject json = glbJson(writeGlb(*model, {}, {}, animations));
        QCOMPARE(json["animations"].toArray().size(), 1);
        QCOMPARE(json["skins"].toArray().size(), 1);
    }

    void writesDataColoursAsACustomAttribute()
    {
        Model3D model;
        model.meshes.push_back({});
        ModelPrimitive p;
        p.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        p.indices = {0, 1, 2};
        p.colors = std::vector<quint8>(12, 255);
        p.colorsAreData = true;
        model.primitives.push_back(p);
        const QJsonObject attributes = glbJson(writeGlb(model, {}))["meshes"][0]["primitives"][0]["attributes"].toObject();
        QVERIFY(attributes.contains("_COLOR_0"));
        QVERIFY(!attributes.contains("COLOR_0"));
    }
};

QTEST_GUILESS_MAIN(TestBfres)
#include "test_bfres.moc"
