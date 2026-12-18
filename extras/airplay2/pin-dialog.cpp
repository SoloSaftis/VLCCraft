// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtWidgets>
#include <cstdio>

// One native editor keeps paste, selection, keyboard and accessibility
// behavior consistent. Draw the four cells without exposing the digits.
class PinEntry final : public QLineEdit {
public:
    PinEntry() {
        setAccessibleName(tr("Four-digit AirPlay code"));
        setEchoMode(Password);
        setInputMethodHints(Qt::ImhDigitsOnly | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
        setValidator(new QRegularExpressionValidator(QRegularExpression("[0-9]{0,4}"), this));
        setFixedSize(268, 78);
        setContextMenuPolicy(Qt::NoContextMenu);
        connect(this, &QLineEdit::cursorPositionChanged, this, [this]{ update(); });
        connect(this, &QLineEdit::selectionChanged, this, [this]{ update(); });
        connect(this, &QLineEdit::textChanged, this, [this]{ update(); });
    }
protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) return;
        setFocus();
        int i = qBound(0, int(event->position().x()) / 68, 3);
        if (i < text().size()) setSelection(i, 1);
        else end(false);
    }
    void mouseMoveEvent(QMouseEvent *) override {}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < 4; ++i) {
            QRectF cell(3 + 68*i, 4, 58, 70);
            bool selected = hasSelectedText() && i >= selectionStart() && i < selectionEnd();
            bool active = hasFocus() && (selected || (!hasSelectedText() && i == qMin(cursorPosition(), 3)));
            p.setPen(QPen(active ? QColor("#62afff") : QColor("#535359"), active ? 2.5 : 1));
            p.setBrush(selected ? QColor("#214776") : QColor("#303035"));
            p.drawRoundedRect(cell, 13, 13);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            if (i < text().size()) p.drawEllipse(cell.center(), 7, 7);
            else if (active) p.fillRect(QRectF(cell.center().x()-1, 25, 2, 28), QColor("#62afff"));
        }
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QDialog dialog;
    dialog.setWindowTitle(QObject::tr("VLCCraft · AirPlay 2"));
    dialog.setWindowFlag(Qt::WindowStaysOnTopHint);
    dialog.setStyleSheet("QDialog {background:#202024;} QLabel {color:#f6f6f8;font-size:15px;}"
        "QPushButton {border:0;border-radius:11px;padding:11px;color:white;background:#414146;font-size:15px;}"
        "QPushButton:hover {background:#54545a;} QPushButton:focus {border:2px solid #89c4ff;padding:9px;}"
        "QPushButton#pair {background:#007aff;font-weight:600;} QPushButton#pair:hover {background:#218bff;}"
        "QPushButton#pair:disabled {background:#29445e;color:#9daebf;}");
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(36, 26, 36, 30);
    layout->setSpacing(12);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    auto label = [&](const QString &text) {
        auto *l = new QLabel(text);
        l->setAlignment(Qt::AlignCenter);
        layout->addWidget(l);
        return l;
    };
    QPixmap logo(120, 94);
    logo.fill(Qt::transparent);
    logo.setDevicePixelRatio(2);
    {
        QPainter p(&logo);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#65b2ff"), 3));
        p.drawRoundedRect(QRectF(3, 3, 54, 34), 5, 5);
        p.setBrush(QColor("#65b2ff"));
        p.setPen(QPen(QColor("#202024"), 2));
        p.drawPolygon(QPolygonF{{30, 23}, {9, 46}, {51, 46}});
    }
    label({})->setPixmap(logo);
    label(QObject::tr("AirPlay 2"))->setStyleSheet("font-size:25px;font-weight:600");
    label(QObject::tr("Enter the four-digit code shown on your TV."))->setStyleSheet("color:#c8c8cf;");
    auto *pin = new PinEntry;
    layout->addWidget(pin, 0, Qt::AlignCenter);
    layout->addSpacing(4);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *cancel = new QPushButton(QObject::tr("Cancel"));
    auto *pair = new QPushButton(QObject::tr("Pair"));
    buttons->addWidget(cancel);
    buttons->addWidget(pair);
    pair->setObjectName("pair");
    pair->setEnabled(false);
    pair->setDefault(true);
    cancel->setAutoDefault(false);
    QObject::connect(pin, &QLineEdit::textChanged, pair, [pair](const QString &text){ pair->setEnabled(text.size() == 4); });
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(pair, &QPushButton::clicked, &dialog, &QDialog::accept);
    pin->setFocus();
    if (dialog.exec() != QDialog::Accepted || pin->text().size() != 4) return 1;
    return std::puts(pin->text().toLatin1().constData()) < 0;
}
