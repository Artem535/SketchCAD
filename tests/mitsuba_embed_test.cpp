#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

#include "photo/mitsuba_embed.h"

class MitsubaEmbedTest : public QObject {
  Q_OBJECT
 private slots:
  void renders_xml_through_cpp_api() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString xml_path = directory.filePath(QStringLiteral("scene.xml"));
    QFile xml(xml_path);
    QVERIFY(xml.open(QIODevice::WriteOnly));
    xml.write(R"(<scene version="3.0.0">
      <integrator type="path"><integer name="max_depth" value="4"/></integrator>
      <sensor type="perspective">
        <float name="fov" value="45"/>
        <transform name="to_world"><lookat origin="0,-4,1" target="0,0,1" up="0,0,1"/></transform>
        <film type="hdrfilm"><integer name="width" value="64"/><integer name="height" value="36"/></film>
        <sampler type="independent"><integer name="sample_count" value="4"/></sampler>
      </sensor>
      <emitter type="constant"/>
      <shape type="sphere">
        <point name="center" x="0" y="0" z="1"/>
        <float name="radius" value="0.7"/>
        <bsdf type="diffuse"><rgb name="reflectance" value="0.8,0.2,0.2"/></bsdf>
      </shape>
    </scene>)");
    xml.close();
    const QString output = directory.filePath(QStringLiteral("scene.png"));
    QString error;
    QVERIFY2(sketchcad::photo::render_mitsuba_xml(xml_path, output, &error),
             qPrintable(error));
    QImage image;
    QVERIFY(image.load(output));
    QCOMPARE(image.width(), 64);
    QCOMPARE(image.height(), 36);
  }
};

QTEST_MAIN(MitsubaEmbedTest)
#include "mitsuba_embed_test.moc"
