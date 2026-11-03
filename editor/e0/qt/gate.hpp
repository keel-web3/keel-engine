// Scripted gate runs for the Qt arm. The Electron arm does the same steps from Playwright. [private]
#pragma once
#include <QApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QProcess>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListView>
#include <QScrollBar>
#include <QTimer>
#include <algorithm>
#include <memory>
#include "shell.hpp"
#ifdef __APPLE__
#include "../shared/native/present.h"
#endif

inline QJsonObject summary(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  auto at = [&](double q) { return v.empty() ? 0.0 : v[std::min(v.size() - 1, size_t(v.size() * q))]; };
  return {{"count", int(v.size())}, {"p50", at(.5)}, {"p95", at(.95)}, {"p99", at(.99)}, {"max", v.empty() ? 0.0 : v.back()}};
}

/** Calls `step(n)` on each event loop turn at about 60 Hz for `ms`, then `done(frame times)`. */
inline void drive(int ms, std::function<void(int)> step, std::function<void(std::vector<double>)> done) {
  auto clock = std::make_shared<QElapsedTimer>();
  auto times = std::make_shared<std::vector<double>>();
  auto timer = new QTimer(qApp);
  timer->setTimerType(Qt::PreciseTimer);
  clock->start();
  auto n = std::make_shared<int>(0);
  auto last = std::make_shared<qint64>(clock->nsecsElapsed());
  QObject::connect(timer, &QTimer::timeout, qApp, [=] {
    step((*n)++);
    QApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    qint64 t = clock->nsecsElapsed();
    times->push_back((t - *last) / 1e6);
    *last = t;
    if (clock->elapsed() > ms) { timer->stop(); timer->deleteLater(); done(*times); }
  });
  timer->start(16);
}

inline std::vector<double> drainPresent() {
#ifdef __APPLE__
  std::vector<float> out(20000);
  int n = e0_present_drain(out.data(), (int)out.size());
  return std::vector<double>(out.begin(), out.begin() + n);
#else
  return {};
#endif
}

inline void runGateIfAsked(Shell& shell) {
  QString startLog = qEnvironmentVariable("KEEL_E0_STARTLOG");
  if (!startLog.isEmpty()) {
    QTimer::singleShot(0, &shell, [startLog] {
      QFile f(startLog); f.open(QIODevice::Append);
      f.write(QJsonDocument(QJsonObject{{"ms", QDateTime::currentMSecsSinceEpoch() - qEnvironmentVariable("KEEL_E0_T0").toLongLong()}}).toJson(QJsonDocument::Compact) + "\n");
      f.close();
      QApplication::exit(0);
    });
    return;
  }
  QString out = qEnvironmentVariable("KEEL_E0_GATE");
  if (out.isEmpty()) return;
  auto result = std::make_shared<QJsonObject>();
  auto finish = [=] {
    QFile f(out); f.open(QIODevice::WriteOnly);
    f.write(QJsonDocument(*result).toJson());
    f.close();
    QApplication::exit(0);
  };
  Shell* s = &shell;
  auto gate8 = [=] {
    s->graph->parentWidget()->raise();
    if (auto* d = qobject_cast<QDockWidget*>(s->graph->parentWidget())) d->raise();
    drive(4000, [=](int n) { s->graph->px -= 4; s->graph->py -= 1; if (n % 30 == 0) s->graph->zoom = n % 60 ? 0.6 : 0.5; s->graph->repaint(); }, [=](std::vector<double> t) {
      (*result)["gate8_graph_ms"] = summary(t);
      // Gate 5: kill the viewport, watch it come back with the scene intact
      s->opSet("hull", "x", 0.42);
      s->link->crash();
      QTimer::singleShot(2500, s, [=] {
        (*result)["gate5_reconnect_ms"] = s->link->lastReconnectMs;
        s->link->ask({{"cmd", "scene.get"}}, [=](QJsonValue v) {
          double x = -1;
          for (auto o : v.toObject()["objects"].toArray()) if (o.toObject()["id"] == "hull") x = o.toObject()["x"].toDouble();
          (*result)["gate5_edit_kept"] = std::abs(x - 0.42) < 1e-3;
          (*result)["gate5_shell_alive"] = true;
          finish();
        });
      });
    });
  };
  auto gate7 = [=] {
    auto* bar = s->tree->verticalScrollBar();
    drive(4000, [=](int n) { bar->setValue(bar->value() + 180); s->tree->viewport()->repaint(); (void)n; }, [=](std::vector<double> t) {
      (*result)["gate7_scroll_ms"] = summary(t);
      gate8();
    });
  };
  // Gate 3: the UI animates hard while frames arrive
  QTimer::singleShot(1500, s, [=] {
    drainPresent();
    s->timeline->playing = true;
    drive(10000, [=](int) { s->timeline->repaint(); s->tree->verticalScrollBar()->setValue(s->tree->verticalScrollBar()->value() + 44); }, [=](std::vector<double>) {
      s->timeline->playing = false;
      (*result)["gate3_present_ms"] = summary(drainPresent());
      s->link->ask({{"cmd", "stats.get"}}, [=](QJsonValue v) { (*result)["gate3_viewport"] = v; gate7(); });
    });
  });
}
