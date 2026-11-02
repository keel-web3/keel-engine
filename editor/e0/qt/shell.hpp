// Qt arm of the E0 look test. Same panels as the Electron arm, same viewport process. [private]
#pragma once
#include <QJsonObject>
#include <QMainWindow>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUndoStack>
#include <QWidget>
#include <functional>
#include <map>
#include <vector>

class QListView;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QPushButton;
class QLabel;
class QFile;

struct Obj { QString id, name, part, color, material; double x, y, w, h, rot; bool visible; };

/** The viewport process and its socket. The shell owns the scene, and replays it on every connect. */
class Link : public QObject {
  Q_OBJECT
public:
  explicit Link(QObject* parent);
  QWidget* host = nullptr;
  void start();
  void stop();
  void send(QJsonObject msg);
  void ask(QJsonObject msg, std::function<void(QJsonValue)> done);
  qint64 pid() const { return proc.processId(); }
  void crash() { proc.kill(); } // SIGKILL, or TerminateProcess on Windows
  QString mode, shm;
  int port = 0;
  int lastReconnectMs = 0;
signals:
  void connected();
private:
  void onLine(const QByteArray& line);
  QProcess proc;
  QTcpServer server;
  QTcpSocket* sock = nullptr;
  QByteArray buffer;
  qint64 killedAt = 0;
  bool stopping = false;
  int rid = 0;
  std::map<int, std::function<void(QJsonValue)>> waiting;
};

class ViewportView : public QWidget {
  Q_OBJECT
public:
  ViewportView(Link* link, QWidget* parent);
  void attach();
  void setReadback(const QString& file);
protected:
  void paintEvent(QPaintEvent*) override;
  void resizeEvent(QResizeEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
private:
  Link* link;
  bool attached = false;
  QFile* file = nullptr;
  uchar* map = nullptr;
  uint seen = 0;
};

class Timeline : public QWidget {
  Q_OBJECT
public:
  Timeline(QJsonArray tracks, QWidget* parent);
  double playhead = 12;
  bool playing = false;
  void tick(double ms);
protected:
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
private:
  std::vector<std::pair<QString, std::vector<std::pair<double, double>>>> rows;
};

/** What each node does. `command` goes to the engine when the node runs. */
struct NodeType { const char* name; const char* color; const char* command; };
extern const std::vector<NodeType> nodeTypes;

class Graph : public QWidget {
  Q_OBJECT
public:
  explicit Graph(QWidget* parent);
  double px = 20, py = 20, zoom = 0.6;
protected:
  void paintEvent(QPaintEvent*) override;
  void mouseMoveEvent(QMouseEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void wheelEvent(QWheelEvent*) override;
private:
  QPointF last;
  std::vector<float> xs, ys;
  std::vector<uint8_t> kinds;
  std::vector<int> links;
};

class Shell : public QMainWindow {
  Q_OBJECT
public:
  Shell();
  ~Shell() override;
  // Commands: panels, menus and tests all go through these.
  void opSet(const QString& id, const QString& field, const QVariant& value);
  void select(const QString& id);
  void setOverlay(bool on);
  Obj& find(const QString& id);

  QUndoStack undo;
  std::vector<Obj> objects;
  QString selected = "hull";
  bool overlay = false;
  Link* link;
  ViewportView* viewport;
  Timeline* timeline;
  Graph* graph;
  QListView* tree;
  QLabel* status;
  std::map<QString, QLineEdit*> numbers;
  QLineEdit* color;
  QComboBox* material;
  QCheckBox* visible;
  QPushButton* viewMode;
  QLabel* path;
  void applyField(const QString& id, const QString& field, const QVariant& value);
private:
  void wire(const Obj& o);
  void replay();
  void refreshInspector();
  QWidget* buildInspector(const QJsonArray& materials);
  void buildMenus();
};

void applyTheme(class QApplication& app);
