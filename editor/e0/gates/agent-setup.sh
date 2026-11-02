#!/bin/sh
# Makes one clean copy per agent task per arm, with the planted bug in task 4's copies. [private]
#   gates/agent-setup.sh <dest>
set -e
src=$(cd "$(dirname "$0")/.." && pwd); dest=$1
for arm in electron qt; do for t in 1 2 3 4 5; do
  d=$dest/$arm-$t; rm -rf "$d"; mkdir -p "$d"
  rsync -a --exclude build --exclude node_modules --exclude results --exclude vendor --exclude dist --exclude 'gates/agent*' --exclude test-results "$src/" "$d/"
  ln -s "$src/vendor" "$d/vendor"
  if [ $arm = electron ]; then rm -rf "$d/qt" "$d/run-qt.sh"; ln -s "$src/electron/node_modules" "$d/electron/node_modules"; mkdir -p "$d/build"; cp -R "$src/build/electron" "$d/build/"
  else rm -rf "$d/electron" "$d/run-electron.sh"; fi
  mkdir -p "$d/build"; cp -R "$src/build/viewport" "$d/build/viewport.src-build"; rm -rf "$d/build/viewport.src-build"
  (cd "$d" && git init -q && git add -A && git -c user.name=e0 -c user.email=e0@local commit -qm start)
done; done
# Task 4: a planted layout bug and the failing test that shows it
d=$dest/electron-4
sed -i '' 's/.num{height:22px;width:100%;/.num{height:22px;width:260px;/' "$d/electron/src/theme.css"
cat >> "$d/electron/test/ui.spec.mjs" <<'T'

test('inspector fields stay inside a narrow panel', async () => {
  await page.locator('[data-slot=right]').getByRole('tab', { name: 'Inspector' }).click()
  const drag = await page.getByTestId('split-right').boundingBox()
  await page.mouse.move(drag.x, drag.y + 200)
  await page.mouse.down()
  await page.mouse.move(drag.x + 160, drag.y + 200)
  await page.mouse.up()
  const panel = await page.locator('[data-slot=right]').boundingBox()
  const field = await page.getByLabel('X', { exact: true }).boundingBox()
  expect(field.x + field.width).toBeLessThanOrEqual(panel.x + panel.width)
})
T
(cd "$d" && git add -A && git -c user.name=e0 -c user.email=e0@local commit -qm 'add test')
d=$dest/qt-4
sed -i '' 's/    e->setAccessibleName(label);/    e->setAccessibleName(label);\n    e->setMinimumWidth(260);/' "$d/qt/shell.cpp"
python3 - "$d/qt/test.cpp" <<'P'
import sys
p=sys.argv[1]; s=open(p).read()
s=s.replace("private:\n  double sceneX()","""  void inspector_fields_stay_inside_a_narrow_panel() {
    auto* w = s->numbers["x"]->parentWidget();
    auto* dock = qobject_cast<QDockWidget*>(w->parentWidget());
    s->resizeDocks({dock}, {150}, Qt::Horizontal);
    QTest::qWait(100);
    QCOMPARE_LE(dock->width(), 200);
    QVERIFY(s->numbers["x"]->mapTo(dock, QPoint(s->numbers["x"]->width(), 0)).x() <= dock->width());
  }
private:
  double sceneX()""").replace('#include <QComboBox>','#include <QComboBox>\n#include <QDockWidget>')
open(p,'w').write(s)
P
(cd "$d" && git add -A && git -c user.name=e0 -c user.email=e0@local commit -qm 'add test')
