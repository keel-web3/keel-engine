#include "shell.hpp"
#include <QAbstractListModel>
#include <algorithm>
#include <cmath>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolBar>
#include <QUndoCommand>
#include <QVBoxLayout>
#include <QHBoxLayout>
#ifdef __APPLE__
#include "../shared/native/present.h"
#endif

static constexpr int kObjCount = 8;

// --- Theme: KEEL Studio tokens, the same values as electron/src/theme.css
void applyTheme(QApplication& app) {
  QFontDatabase::addApplicationFont(QString(E0_SHARED) + "/fonts/KeelText.ttf");
  QFontDatabase::addApplicationFont(QString(E0_SHARED) + "/fonts/KeelDisplay.ttf");
  app.setStyle("Fusion");
  QFont f("Stratus Text");
  f.setPixelSize(12);
  app.setFont(f);
  app.setStyleSheet(R"(
    * { color: #f2f3f5; }
    QMainWindow, QWidget { background: #15171b; }
    QMainWindow::separator { background: #2a2e35; width: 1px; height: 1px; }
    QDockWidget { titlebar-close-icon: none; }
    QDockWidget::title { background: #08090b; padding: 5px 8px; border-bottom: 1px solid #2a2e35; }
    QTabBar { background: #08090b; }
    QTabBar::tab { background: #08090b; color: #a0a6b1; padding: 5px 12px; min-width: 70px; font-size: 11px; border: 0; }
    QTabBar::tab:selected { background: #15171b; color: #f2f3f5; border-top: 2px solid #4553e6; }
    QListView { background: #15171b; border: 0; outline: 0; }
    QLineEdit { background: #08090b; border: 1px solid #2a2e35; border-radius: 2px; height: 20px; padding: 0 6px; font-family: Menlo; font-size: 11px; }
    QLineEdit:focus { border-color: #8d9bff; }
    QComboBox { background: #08090b; border: 1px solid #2a2e35; border-radius: 2px; height: 20px; padding: 0 6px; }
    QComboBox QAbstractItemView { background: #1b1e23; selection-background-color: #4553e6; }
    QPushButton { background: #1b1e23; border: 1px solid #3b404a; border-radius: 2px; min-height: 20px; padding: 0 10px; font-size: 10px; font-weight: 800; }
    QPushButton:hover { border-color: #8d9bff; color: #8d9bff; }
    QPushButton:disabled { color: #7b818c; }
    QMenu { background: #1b1e23; border: 1px solid #3b404a; }
    QMenu::item { padding: 4px 16px; }
    QMenu::item:selected { background: #4553e6; }
    QLabel#sec { color: #7b818c; font-family: Menlo; font-size: 10px; }
    QLabel#path { color: #8d9bff; font-family: Menlo; font-size: 11px; }
    QStatusBar { background: #08090b; color: #7b818c; font-family: Menlo; font-size: 11px; }
    QToolBar { background: #08090b; border: 0; spacing: 6px; padding: 2px 8px; }
  )");
}

// --- Viewport process
Link::Link(QObject* parent) : QObject(parent) {
#ifdef _WIN32
  mode = "child";
#elif defined(__APPLE__)
  mode = "surface";
#else
  mode = "readback";
#endif
  if (qEnvironmentVariableIsSet("KEEL_E0_VP_MODE")) mode = qEnvironmentVariable("KEEL_E0_VP_MODE");
  shm = QDir::tempPath() + QString("/keel-e0-qt-frames-%1").arg(QCoreApplication::applicationPid());
  port = qEnvironmentVariableIsSet("KEEL_E0_PORT") ? qEnvironmentVariableIntValue("KEEL_E0_PORT") : 50000 + (QCoreApplication::applicationPid() % 2000) * 2;
  proc.setProcessChannelMode(QProcess::ForwardedChannels);
  connect(&proc, &QProcess::finished, this, [this] {
    sock = nullptr;
    if (stopping) return;
    killedAt = QDateTime::currentMSecsSinceEpoch();
    QTimer::singleShot(30, this, &Link::start);
  });
  connect(&server, &QTcpServer::newConnection, this, [this] {
    sock = server.nextPendingConnection();
    sock->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    connect(sock, &QTcpSocket::readyRead, this, [this, s = sock] {
      buffer += s->readAll();
      int at;
      while ((at = buffer.indexOf('\n')) >= 0) { onLine(buffer.left(at)); buffer.remove(0, at + 1); }
    });
    lastReconnectMs = killedAt ? int(QDateTime::currentMSecsSinceEpoch() - killedAt) : 0;
    killedAt = 0;
    emit connected();
  });
  // Windows reserves whole port ranges for Hyper-V and WSL, so a busy or refused port means try the next pair.
  while (!server.listen(QHostAddress::LocalHost, port)) port += 2;
}

void Link::start() {
  #ifdef _WIN32
  QString exe = qEnvironmentVariable("KEEL_E0_VIEWPORT", QString(E0_SHARED) + "/../build/viewport/Release/keel-e0-viewport.exe");
#else
  QString exe = qEnvironmentVariable("KEEL_E0_VIEWPORT", QString(E0_SHARED) + "/../build/viewport/keel-e0-viewport");
#endif
  QStringList args{"--port", QString::number(port), "--mode", mode};
  if (mode == "readback") args << "--shm" << shm << "--size" << "960x540";
  if (mode == "child") args << "--parent" << QString::number(quint64(host->winId()));
  if (qEnvironmentVariable("KEEL_E0_PLANT_BUG") == "1") args << "--plant-bug";
  proc.start(exe, args);
}

void Link::stop() {
  stopping = true;
  proc.kill();
  proc.waitForFinished(1000);
  QFile::remove(shm);
}

void Link::send(QJsonObject msg) {
  if (sock) sock->write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + "\n");
}

void Link::ask(QJsonObject msg, std::function<void(QJsonValue)> done) {
  msg["rid"] = ++rid;
  waiting[rid] = std::move(done);
  send(msg);
}

void Link::onLine(const QByteArray& line) {
  QJsonObject m = QJsonDocument::fromJson(line).object();
  int id = m["rid"].toInt();
  auto it = waiting.find(id);
  if (id && it != waiting.end()) { it->second(m["result"]); waiting.erase(it); return; }
#ifdef __APPLE__
  if (m["evt"] == "hello") {
    std::vector<unsigned> ids;
    for (auto v : m["surfaces"].toArray()) ids.push_back((unsigned)v.toDouble());
    e0_present_bind(ids.data(), (int)ids.size(), m["width"].toInt(), m["height"].toInt());
  }
#endif
}

ViewportView::ViewportView(Link* l, QWidget* parent) : QWidget(parent), link(l) {
  setObjectName("Viewport");
  setAttribute(Qt::WA_NativeWindow);
  setAttribute(Qt::WA_OpaquePaintEvent);
  setMinimumSize(120, 80);
}

void ViewportView::attach() {
#ifdef __APPLE__
  if (link->mode == "surface" && !attached) {
    attached = true;
    e0_present_start((void*)winId(), link->port + 1);
    e0_present_rect(0, 0, width(), height());
  }
#endif
}

void ViewportView::setReadback(const QString& name) {
  auto* timer = new QTimer(this);
  connect(timer, &QTimer::timeout, this, [this, name] {
    if (!map) {
      delete file;
      file = new QFile(name, this);
      if (!file->open(QIODevice::ReadOnly) || file->size() < 64) return;
      map = file->map(0, file->size());
    }
    auto* head = (const uint*)map;
    if (head[0] != seen) { seen = head[0]; update(); }
  });
  timer->start(8);
}

void ViewportView::paintEvent(QPaintEvent*) {
  QPainter p(this);
  if (!map) { p.fillRect(rect(), QColor("#05070a")); return; }
  auto* head = (const uint*)map;
  QImage img(map + 64, int(head[1]), int(head[2]), QImage::Format_ARGB32);
  p.drawImage(rect(), img);
}

void ViewportView::resizeEvent(QResizeEvent* e) {
  QWidget::resizeEvent(e);
#ifdef __APPLE__
  if (attached) e0_present_rect(0, 0, width(), height());
#endif
  if (link->mode == "child") link->send({{"cmd", "view.rect"}, {"x", 0}, {"y", 0}, {"w", width()}, {"h", height()}, {"scale", devicePixelRatioF()}});
}

void ViewportView::mousePressEvent(QMouseEvent*) { link->send({{"cmd", "input.click"}}); }

// --- Timeline
static constexpr double kGutter = 96, kRow = 26;

Timeline::Timeline(QJsonArray tracks, QWidget* parent) : QWidget(parent) {
  setObjectName("Timeline");
  setMinimumHeight(120);
  setAttribute(Qt::WA_OpaquePaintEvent);
  for (auto t : tracks) {
    std::vector<std::pair<double, double>> spans;
    for (auto s : t.toObject()["spans"].toArray()) spans.push_back({s.toArray()[0].toDouble(), s.toArray()[1].toDouble()});
    rows.push_back({t.toObject()["name"].toString(), spans});
  }
}

void Timeline::tick(double ms) {
  if (!playing) return;
  playhead = fmod(playhead + ms * 0.01, 100);
  update();
}

void Timeline::paintEvent(QPaintEvent*) {
  QPainter g(this);
  g.fillRect(rect(), QColor("#15171b"));
  double w = width();
  auto x = [&](double t) { return kGutter + t / 100 * (w - kGutter - 8); };
  int n = 0;
  for (auto& r : rows) {
    double y = n * kRow;
    g.fillRect(QRectF(0, y + kRow - 1, w, 1), QColor("#2a2e35"));
    g.setPen(QColor("#a0a6b1"));
    g.drawText(QPointF(8, y + 17), r.first);
    QColor c(n == 0 ? "#8d9bff" : n == 3 ? "#3b404a" : "#4553e6");
    for (auto& s : r.second) g.fillRect(QRectF(x(s.first), y + 5, x(s.second) - x(s.first), kRow - 11), c);
    n++;
  }
  g.fillRect(QRectF(x(playhead), 0, 1.5, height()), QColor("#ffd479"));
}

void Timeline::mousePressEvent(QMouseEvent* e) {
  playhead = std::clamp((e->position().x() - kGutter) / (width() - kGutter - 8) * 100, 0.0, 100.0);
  update();
}

// --- Graph
const std::vector<NodeType> nodeTypes = {
  {"Spawn", "#4553e6", "scene.get"},
  {"Move", "#8d9bff", "scene.set"},
  {"Capture", "#ffd479", "capture.frame"},
};

Graph::Graph(QWidget* parent) : QWidget(parent) {
  setObjectName("Graph");
  setAttribute(Qt::WA_OpaquePaintEvent);
  const int count = 5000;
  xs.resize(count); ys.resize(count); kinds.resize(count); links.resize(count);
  for (int i = 0; i < count; i++) {
    xs[i] = (i % 100) * 150.f;
    ys[i] = (i / 100) * 70.f;
    kinds[i] = uint8_t(i % nodeTypes.size());
    links[i] = i ? i - 1 - (i % 3 == 0 ? 2 : 0) : 0;
    if (links[i] < 0) links[i] = 0;
  }
}

void Graph::paintEvent(QPaintEvent*) {
  QPainter g(this);
  double w = width(), h = height();
  g.fillRect(rect(), QColor("#0c0d10"));
  double nw = 120 * zoom, nh = 44 * zoom;
  g.setPen(QColor("#3b404a"));
  for (size_t i = 1; i < xs.size(); i++) {
    double x = xs[i] * zoom + px, y = ys[i] * zoom + py;
    if (x < -nw * 2 || y < -nh * 2 || x > w + nw || y > h + nh) continue;
    int l = links[i];
    g.drawLine(QPointF(xs[l] * zoom + px + nw, ys[l] * zoom + py + nh / 2), QPointF(x, y + nh / 2));
  }
  for (size_t i = 0; i < xs.size(); i++) {
    double x = xs[i] * zoom + px, y = ys[i] * zoom + py;
    if (x < -nw || y < -nh || x > w || y > h) continue;
    auto& t = nodeTypes[kinds[i]];
    g.fillRect(QRectF(x, y, nw, nh), QColor("#1b1e23"));
    g.fillRect(QRectF(x, y, nw, 3), QColor(t.color));
    if (zoom > 0.35) { g.setPen(QColor("#a0a6b1")); g.drawText(QPointF(x + 6, y + 18 * zoom), t.name); }
  }
}

void Graph::mousePressEvent(QMouseEvent* e) { last = e->position(); }
void Graph::mouseMoveEvent(QMouseEvent* e) {
  px += e->position().x() - last.x(); py += e->position().y() - last.y();
  last = e->position();
  update();
}
void Graph::wheelEvent(QWheelEvent* e) {
  zoom = std::clamp(zoom * (e->angleDelta().y() > 0 ? 1.1 : 0.9), 0.1, 2.0);
  update();
}

// --- Virtual tree: 100,000 rows from one formula, matching shared/fixture.mjs
class TreeModel : public QAbstractListModel {
public:
  TreeModel(const std::vector<Obj>& o, QObject* p) : QAbstractListModel(p), objs(o) {}
  int rowCount(const QModelIndex&) const override { return 100000; }
  QVariant data(const QModelIndex& i, int role) const override {
    int r = i.row();
    int depth; QString name, id;
    if (r < (int)objs.size()) { depth = 1; name = objs[r].name; id = objs[r].id; }
    else {
      int n = r - (int)objs.size();
      if (n % 100 == 0) { depth = 0; name = QString("Group %1").arg(n / 100); }
      else { depth = 1 + (n % 7 == 0 ? 1 : 0); name = QString("Piece %1").arg(n); }
    }
    if (role == Qt::DisplayRole) return name;
    if (role == Qt::UserRole) return id;
    if (role == Qt::UserRole + 1) return depth;
    return {};
  }
private:
  const std::vector<Obj>& objs;
};

class RowDelegate : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {100, 22}; }
  void paint(QPainter* g, const QStyleOptionViewItem& o, const QModelIndex& i) const override {
    bool on = o.state & QStyle::State_Selected;
    if (on) { g->fillRect(o.rect, QColor(69, 83, 230, 46)); g->fillRect(o.rect.x(), o.rect.y(), 2, o.rect.height(), QColor("#4553e6")); }
    else if (o.state & QStyle::State_MouseOver) g->fillRect(o.rect, QColor("#1b1e23"));
    g->setPen(QColor("#f2f3f5"));
    g->drawText(o.rect.adjusted(8 + i.data(Qt::UserRole + 1).toInt() * 12, 0, -40, 0), Qt::AlignVCenter, i.data().toString());
    g->setPen(QColor("#7b818c"));
    g->drawText(o.rect.adjusted(0, 0, -8, 0), Qt::AlignVCenter | Qt::AlignRight, QString::number(i.row()));
  }
};

// --- Undo
class SetField : public QUndoCommand {
public:
  SetField(Shell* s, QString i, QString f, QVariant a, QVariant b) : shell(s), id(i), field(f), from(a), to(b) {}
  void undo() override { shell->applyField(id, field, from); }
  void redo() override { shell->applyField(id, field, to); }
private:
  Shell* shell; QString id, field; QVariant from, to;
};

// --- Shell
Obj& Shell::find(const QString& id) { for (auto& o : objects) if (o.id == id) return o; return objects[0]; }

static QVariant get(const Obj& o, const QString& f) {
  if (f == "x") return o.x; if (f == "y") return o.y; if (f == "w") return o.w; if (f == "h") return o.h; if (f == "rot") return o.rot;
  if (f == "color") return o.color; if (f == "material") return o.material; if (f == "visible") return o.visible;
  return {};
}

void Shell::wire(const Obj& o) {
  link->send({{"cmd", "scene.set"}, {"id", o.id}, {"x", o.x}, {"y", o.y}, {"w", o.w}, {"h", o.h}, {"rot", o.rot}, {"color", o.color}, {"visible", o.visible}});
}

void Shell::applyField(const QString& id, const QString& f, const QVariant& v) {
  Obj& o = find(id);
  if (f == "x") o.x = v.toDouble(); else if (f == "y") o.y = v.toDouble(); else if (f == "w") o.w = v.toDouble();
  else if (f == "h") o.h = v.toDouble(); else if (f == "rot") o.rot = v.toDouble();
  else if (f == "color") o.color = v.toString(); else if (f == "material") o.material = v.toString();
  else if (f == "visible") o.visible = v.toBool();
  wire(o);
  refreshInspector();
}

void Shell::opSet(const QString& id, const QString& f, const QVariant& v) {
  QVariant from = get(find(id), f);
  if (from == v) return;
  undo.push(new SetField(this, id, f, from, v));
}

void Shell::select(const QString& id) { selected = id; refreshInspector(); }

void Shell::setOverlay(bool on) {
  overlay = on;
  link->send({{"cmd", "overlay.set"}, {"on", on}});
}

void Shell::replay() {
  for (auto& o : objects) wire(o);
  setOverlay(overlay);
}

void Shell::refreshInspector() {
  const Obj& o = find(selected);
  path->setText(o.part);
  for (auto& [f, edit] : numbers) if (!edit->hasFocus()) edit->setText(QString::number(get(o, f).toDouble()));
  color->setText(o.color);
  QSignalBlocker b1(material), b2(visible);
  material->setCurrentText(o.material);
  visible->setChecked(o.visible);
}

QWidget* Shell::buildInspector(const QJsonArray& materials) {
  auto* w = new QWidget;
  w->setObjectName("Inspector");
  auto* col = new QVBoxLayout(w);
  col->setContentsMargins(8, 6, 8, 8);
  col->setSpacing(4);
  path = new QLabel; path->setObjectName("path");
  col->addWidget(path);
  auto sec = [&](const char* t) { auto* l = new QLabel(t); l->setObjectName("sec"); col->addWidget(l); };
  auto* form = new QFormLayout;
  form->setVerticalSpacing(4);
  form->setLabelAlignment(Qt::AlignLeft);
  sec("TRANSFORM");
  col->addLayout(form);
  for (auto [label, f] : std::vector<std::pair<const char*, const char*>>{{"X", "x"}, {"Y", "y"}, {"Width", "w"}, {"Height", "h"}, {"Rotate", "rot"}}) {
    auto* e = new QLineEdit;
    e->setAccessibleName(label);
    numbers[f] = e;
    connect(e, &QLineEdit::editingFinished, this, [this, e, field = QString(f)] { opSet(selected, field, e->text().toDouble()); });
    form->addRow(label, e);
  }
  sec("LOOK");
  auto* look = new QFormLayout;
  look->setVerticalSpacing(4);
  col->addLayout(look);
  color = new QLineEdit;
  color->setAccessibleName("Colour");
  connect(color, &QLineEdit::editingFinished, this, [this] { opSet(selected, "color", color->text()); });
  look->addRow("Colour", color);
  material = new QComboBox;
  material->setAccessibleName("Material");
  for (auto m : materials) material->addItem(m.toString());
  connect(material, &QComboBox::currentTextChanged, this, [this](const QString& t) { opSet(selected, "material", t); });
  look->addRow("Material", material);
  visible = new QCheckBox;
  visible->setAccessibleName("Visible");
  connect(visible, &QCheckBox::toggled, this, [this](bool on) { opSet(selected, "visible", on); });
  look->addRow("Visible", visible);
  auto* acts = new QHBoxLayout;
  auto* un = new QPushButton("UNDO"), *re = new QPushButton("REDO");
  connect(un, &QPushButton::clicked, &undo, &QUndoStack::undo);
  connect(re, &QPushButton::clicked, &undo, &QUndoStack::redo);
  connect(&undo, &QUndoStack::canUndoChanged, un, &QWidget::setEnabled);
  connect(&undo, &QUndoStack::canRedoChanged, re, &QWidget::setEnabled);
  un->setEnabled(false); re->setEnabled(false);
  acts->addWidget(un); acts->addWidget(re); acts->addStretch();
  col->addLayout(acts);
  col->addStretch();
  return w;
}

void Shell::buildMenus() {
  auto* file = menuBar()->addMenu("File");
  auto* settings = file->addAction("Settings…");
  settings->setShortcut(QKeySequence::Preferences);
  settings->setMenuRole(QAction::PreferencesRole); // Qt moves it to the app menu on Mac
  auto* edit = menuBar()->addMenu("Edit");
  auto* un = edit->addAction("Undo", &undo, &QUndoStack::undo); un->setShortcut(QKeySequence::Undo);
  auto* re = edit->addAction("Redo", &undo, &QUndoStack::redo); re->setShortcuts(QKeySequence::Redo);
  auto* view = menuBar()->addMenu("View");
  auto* ov = view->addAction("Toggle overlay");
  ov->setShortcut(QKeySequence("Ctrl+O"));
  connect(ov, &QAction::triggered, this, [this] { setOverlay(!overlay); });
}

Shell::Shell() {
  setWindowTitle("KEEL Editor test shell (Qt)");
  resize(1440, 900);
  QFile f(QString(E0_SHARED) + "/fixture.json");
  f.open(QIODevice::ReadOnly);
  QJsonObject fix = QJsonDocument::fromJson(f.readAll()).object();
  for (auto v : fix["objects"].toArray()) {
    auto o = v.toObject();
    objects.push_back({o["id"].toString(), o["name"].toString(), o["part"].toString(), o["color"].toString(), o["material"].toString(), o["x"].toDouble(), o["y"].toDouble(), o["w"].toDouble(), o["h"].toDouble(), o["rot"].toDouble(), o["visible"].toBool()});
  }
  setDockOptions(AllowTabbedDocks | AllowNestedDocks | AnimatedDocks);
  setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
  setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
  setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

  auto* centre = new QWidget;
  auto* col = new QVBoxLayout(centre);
  col->setContentsMargins(0, 0, 0, 0); col->setSpacing(0);
  link = new Link(this);
  auto* bar = new QToolBar;
  bar->addWidget(new QLabel("Viewport"));
  viewMode = new QPushButton("lit ▾");
  viewMode->setObjectName("view-mode");
  auto* modes = new QMenu(viewMode);
  for (auto* m : {"lit", "wire", "part ids"}) modes->addAction(m, this, [this, m] { viewMode->setText(QString(m) + " ▾"); });
  viewMode->setMenu(modes);
  bar->addWidget(viewMode);
  auto* ov = new QPushButton("OVERLAY");
  ov->setObjectName("overlay");
  connect(ov, &QPushButton::clicked, this, [this] { setOverlay(!overlay); });
  bar->addWidget(ov);
  col->addWidget(bar);
  viewport = new ViewportView(link, centre);
  link->host = viewport;
  col->addWidget(viewport, 1);
  setCentralWidget(centre);

  tree = new QListView;
  tree->setObjectName("Scene tree");
  tree->setUniformItemSizes(true);
  tree->setMouseTracking(true);
  tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  tree->setModel(new TreeModel(objects, tree));
  tree->setItemDelegate(new RowDelegate(tree));
  connect(tree->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& i) {
    QString id = i.data(Qt::UserRole).toString();
    if (!id.isEmpty()) select(id);
  });
  auto dock = [&](const char* title, QWidget* w, Qt::DockWidgetArea area) {
    auto* d = new QDockWidget(title, this);
    d->setObjectName(title);
    d->setWidget(w);
    d->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(area, d);
    return d;
  };
  auto* scene = dock("SCENE", tree, Qt::LeftDockWidgetArea);
  auto* insp = dock("INSPECTOR", buildInspector(fix["materials"].toArray()), Qt::RightDockWidgetArea);
  timeline = new Timeline(fix["tracks"].toArray(), this);
  auto* tcol = new QWidget;
  auto* tl = new QVBoxLayout(tcol);
  tl->setContentsMargins(0, 0, 0, 0); tl->setSpacing(0);
  auto* play = new QPushButton("PLAY");
  play->setObjectName("play");
  connect(play, &QPushButton::clicked, this, [this, play] { timeline->playing = !timeline->playing; play->setText(timeline->playing ? "PAUSE" : "PLAY"); });
  auto* tb = new QToolBar; tb->addWidget(play);
  tl->addWidget(tb); tl->addWidget(timeline, 1);
  auto* tdock = dock("TIMELINE", tcol, Qt::BottomDockWidgetArea);
  graph = new Graph(this);
  auto* gdock = dock("GRAPH", graph, Qt::BottomDockWidgetArea);
  tabifyDockWidget(tdock, gdock);
  tdock->raise();
  resizeDocks({scene, insp}, {260, 300}, Qt::Horizontal);
  resizeDocks({tdock}, {200}, Qt::Vertical);

  status = new QLabel("Starting viewport");
  statusBar()->addWidget(status);
  buildMenus();
  refreshInspector();

  auto* clock = new QTimer(this);
  connect(clock, &QTimer::timeout, this, [this] { timeline->tick(16); });
  clock->start(16);

  connect(link, &Link::connected, this, [this] {
    replay();
    if (link->mode == "readback") viewport->setReadback(link->shm);
    status->setText(link->lastReconnectMs ? QString("Viewport back in %1 ms").arg(link->lastReconnectMs) : "Viewport: " + link->mode);
  });
  viewport->attach();
  link->start();
}

Shell::~Shell() { link->stop(); }
