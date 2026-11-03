// The Qt arm's UI suite. Same checks as electron/test/ui.spec.mjs. [private]
#include <QComboBox>
#include <QCheckBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QtTest>
#include "shell.hpp"

class Suite : public QObject {
  Q_OBJECT
  Shell* s = nullptr;
private slots:
  void initTestCase() {
    applyTheme(*qApp);
    s = new Shell;
    s->show();
    QTRY_VERIFY(s->status->text().startsWith("Viewport"));
  }
  void cleanupTestCase() { delete s; }

  void inspector_shows_selected_part() {
    s->select("wing_l");
    QCOMPARE(s->path->text(), "ship(seed: 7).wing[0]");
    s->select("hull");
  }
  void edit_undo_redo_reach_the_viewport() {
    auto* x = s->numbers["x"];
    x->setText("0.61");
    QMetaObject::invokeMethod(x, "editingFinished");
    QCOMPARE(s->find("hull").x, 0.61);
    QCOMPARE(sceneX(), 0.61);
    s->undo.undo();
    QCOMPARE(s->find("hull").x, 0.5);
    QCOMPARE(sceneX(), 0.5);
    s->undo.redo();
    QCOMPARE(sceneX(), 0.61);
    s->undo.undo();
  }
  void tree_is_virtual_and_selects() {
    QCOMPARE(s->tree->model()->rowCount({}), 100000);
    s->tree->scrollToBottom();
    QVERIFY(s->tree->verticalScrollBar()->value() > 1000000);
    s->tree->scrollToTop();
    s->tree->setCurrentIndex(s->tree->model()->index(2, 0));
    QCOMPARE(s->selected, "wing_l");
    s->tree->setCurrentIndex(s->tree->model()->index(0, 0));
  }
  void overlay_crosses_the_process_line() {
    s->setOverlay(true);
    bool done = false, on = false;
    s->link->ask({{"cmd", "scene.get"}}, [&](QJsonValue v) { on = v.toObject()["overlay"].toBool(); done = true; });
    QTRY_VERIFY(done);
    QVERIFY(on);
    s->setOverlay(false);
  }
  void timeline_scrubs() {
    QTest::mouseClick(s->timeline, Qt::LeftButton, {}, {s->timeline->width() / 2, 20});
    QVERIFY(s->timeline->playhead > 30 && s->timeline->playhead < 70);
  }
  void viewport_survives_a_kill() {
    s->opSet("hull", "y", 0.44);
    s->link->crash();
    QTRY_VERIFY_WITH_TIMEOUT(s->link->lastReconnectMs > 0, 3000);
    QTest::qWait(50);
    bool done = false; double y = 0;
    s->link->ask({{"cmd", "scene.get"}}, [&](QJsonValue v) {
      for (auto o : v.toObject()["objects"].toArray()) if (o.toObject()["id"] == "hull") y = o.toObject()["y"].toDouble();
      done = true;
    });
    QTRY_VERIFY(done);
    QCOMPARE(y, 0.44);
    s->undo.undo();
  }
private:
  double sceneX() {
    bool done = false; double x = -1;
    s->link->ask({{"cmd", "scene.get"}}, [&](QJsonValue v) {
      for (auto o : v.toObject()["objects"].toArray()) if (o.toObject()["id"] == "hull") x = o.toObject()["x"].toDouble();
      done = true;
    });
    QTest::qWaitFor([&] { return done; }, 2000);
    return std::round(x * 10000) / 10000;
  }
};

QTEST_MAIN(Suite)
#include "test.moc"
