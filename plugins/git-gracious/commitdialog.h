// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QStackedWidget;

namespace GitGracious
{
class CommitDialog final : public QDialog
{
    Q_OBJECT

public:
    CommitDialog(const QString &root, int stagedCount, QWidget *parent);

    void setSubmitting(bool submitting);
    void showFailure(const QString &error);

    void reject() override;

Q_SIGNALS:
    void commitRequested(const QString &message);

private:
    void updateMessage();

    QComboBox *m_mode;
    QComboBox *m_type;
    QLineEdit *m_scope;
    QLineEdit *m_summary;
    QCheckBox *m_breaking;
    QPlainTextEdit *m_body;
    QPlainTextEdit *m_footer;
    QPlainTextEdit *m_freeForm;
    QPlainTextEdit *m_preview;
    QStackedWidget *m_pages;
    QLabel *m_guidance;
    QLabel *m_error;
    QDialogButtonBox *m_buttons;
    bool m_submitting = false;
};
}
