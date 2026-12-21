#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QUrl>
#include <QtTest>

#include "house/house_controller.h"
#include "materials/materials_controller.h"

class MaterialsQmlTest : public QObject {
  Q_OBJECT
 private slots:
  void page_loads_and_binds_the_catalog() {
    HouseController house;
    MaterialsController materials(&house);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("materials"),
                                             &materials);
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                                     QStringLiteral("/app/MaterialsPane.qml")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QObject* object = component.create();
    QVERIFY(object);
    QCOMPARE(object->objectName(), QStringLiteral("materialsPane"));
    delete object;
  }
};

QTEST_MAIN(MaterialsQmlTest)
#include "materials_qml_test.moc"
