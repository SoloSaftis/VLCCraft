// SPDX-License-Identifier: GPL-3.0-or-later
#define main dialogMain
#include "pin-dialog.cpp"
#undef main
#include <QTest>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    PinEntry entry;
    entry.show();
    QTest::keyClicks(&entry, "0x1234");
    if (entry.text() != "0123") return 1;
    QTest::keyClick(&entry, Qt::Key_Backspace);
    if (entry.text() != "012") return 2;
    entry.selectAll();
    QApplication::clipboard()->setText("0012");
    QTest::keySequence(&entry, QKeySequence::Paste);
    if (entry.text() != "0012") return 3;
    QTest::mouseClick(&entry, Qt::LeftButton, {}, QPoint(100, 36));
    QTest::keyClicks(&entry, "5");
    if (entry.text() != "0512") return 4;
    return 0;
}
