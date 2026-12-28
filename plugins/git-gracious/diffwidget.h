// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QWidget>

class QPlainTextEdit;
class QStackedWidget;

namespace GitGracious
{
class DiffWidget final : public QWidget
{
public:
    DiffWidget(const QString &title, const QString &path, const QString &comparison);
    void setDiff(const QByteArray &output);

private:
    void updateView();

    QStackedWidget *m_pages;
    QPlainTextEdit *m_before;
    QPlainTextEdit *m_after;
    QPlainTextEdit *m_unified;
    bool m_sideBySide = true;
    bool m_hasHunks = false;
};
}
