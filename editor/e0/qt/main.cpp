#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QTimer>
#include "shell.hpp"
#include "gate.hpp"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  applyTheme(app);
  Shell shell;
  if (qEnvironmentVariable("KEEL_E0_NOFOCUS") == "1") shell.setAttribute(Qt::WA_ShowWithoutActivating);
  if (qEnvironmentVariable("KEEL_E0_HIDE") != "1") shell.show();
  runGateIfAsked(shell);
  return app.exec();
}
