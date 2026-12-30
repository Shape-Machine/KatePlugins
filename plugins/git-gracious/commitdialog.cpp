// SPDX-License-Identifier: GPL-2.0-or-later

#include "commitdialog.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace GitGracious
{
CommitDialog::CommitDialog(const QString &root, int stagedCount, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(i18n("Commit Staged Changes"));
    resize(620, 580);
    auto *layout = new QVBoxLayout(this);
    auto *repository = new QLabel(root, this);
    repository->setTextFormat(Qt::PlainText);
    repository->setTextInteractionFlags(Qt::TextSelectableByMouse);
    repository->setWordWrap(true);
    layout->addWidget(repository);
    layout->addWidget(new QLabel(i18np("%1 staged file", "%1 staged files", stagedCount), this));

    m_mode = new QComboBox(this);
    m_mode->addItems({i18n("Conventional Commit"), i18n("Free-form")});
    auto *modeLayout = new QFormLayout;
    modeLayout->addRow(i18n("Message format:"), m_mode);
    layout->addLayout(modeLayout);

    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages, 1);
    auto *conventional = new QWidget(m_pages);
    auto *form = new QFormLayout(conventional);
    form->setContentsMargins(0, 0, 0, 0);
    m_type = new QComboBox(conventional);
    m_type->setEditable(true);
    m_type->setInsertPolicy(QComboBox::NoInsert);
    m_type->addItems({QStringLiteral("feat"), QStringLiteral("fix"), QStringLiteral("docs"), QStringLiteral("style"),
                      QStringLiteral("refactor"), QStringLiteral("perf"), QStringLiteral("test"), QStringLiteral("build"),
                      QStringLiteral("ci"), QStringLiteral("chore"), QStringLiteral("revert")});
    m_type->setCurrentIndex(-1);
    m_type->lineEdit()->setPlaceholderText(i18n("Choose or enter a type"));
    m_scope = new QLineEdit(conventional);
    m_summary = new QLineEdit(conventional);
    m_breaking = new QCheckBox(i18n("Breaking change"), conventional);
    m_body = new QPlainTextEdit(conventional);
    m_footer = new QPlainTextEdit(conventional);
    form->addRow(i18n("Type:"), m_type);
    form->addRow(i18n("Scope (optional):"), m_scope);
    form->addRow(i18n("Summary:"), m_summary);
    form->addRow(QString(), m_breaking);
    form->addRow(i18n("Body (optional):"), m_body);
    form->addRow(i18n("Footer (optional):"), m_footer);
    m_pages->addWidget(conventional);

    m_freeForm = new QPlainTextEdit(m_pages);
    m_freeForm->setAccessibleName(i18n("Commit message"));
    m_freeForm->setPlaceholderText(i18n("Enter a commit message"));
    m_pages->addWidget(m_freeForm);

    m_guidance = new QLabel(this);
    m_guidance->setWordWrap(true);
    layout->addWidget(m_guidance);
    auto *previewLabel = new QLabel(i18n("Message preview"), this);
    m_preview = new QPlainTextEdit(this);
    m_preview->setAccessibleName(previewLabel->text());
    m_preview->setReadOnly(true);
    layout->addWidget(previewLabel);
    layout->addWidget(m_preview, 1);

    m_error = new QLabel(this);
    m_error->setTextFormat(Qt::PlainText);
    m_error->setWordWrap(true);
    m_error->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_error->hide();
    layout->addWidget(m_error);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(i18n("Commit"));
    layout->addWidget(m_buttons);

    connect(m_mode, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_pages->setCurrentIndex(index);
        updateMessage();
    });
    connect(m_type, &QComboBox::currentTextChanged, this, &CommitDialog::updateMessage);
    connect(m_scope, &QLineEdit::textChanged, this, &CommitDialog::updateMessage);
    connect(m_summary, &QLineEdit::textChanged, this, &CommitDialog::updateMessage);
    connect(m_breaking, &QCheckBox::toggled, this, &CommitDialog::updateMessage);
    for (auto *edit : {m_body, m_footer, m_freeForm}) {
        connect(edit, &QPlainTextEdit::textChanged, this, &CommitDialog::updateMessage);
    }
    connect(m_buttons, &QDialogButtonBox::accepted, this, [this] {
        Q_EMIT commitRequested(m_preview->toPlainText());
    });
    connect(m_buttons, &QDialogButtonBox::rejected, this, &CommitDialog::reject);
    updateMessage();
    m_type->setFocus();
}

void CommitDialog::setSubmitting(bool submitting)
{
    m_submitting = submitting;
    m_mode->setEnabled(!submitting);
    m_pages->setEnabled(!submitting);
    m_buttons->button(QDialogButtonBox::Cancel)->setEnabled(!submitting);
    m_error->hide();
    updateMessage();
}

void CommitDialog::showFailure(const QString &error)
{
    setSubmitting(false);
    m_error->setText(error);
    m_error->show();
}

void CommitDialog::reject()
{
    if (!m_submitting) {
        QDialog::reject();
    }
}

void CommitDialog::updateMessage()
{
    bool valid = false;
    QString guidance;
    QString message;
    if (m_mode->currentIndex() == 0) {
        const QString type = m_type->currentText().trimmed();
        const QString scope = m_scope->text().trimmed();
        const QString summary = m_summary->text().trimmed();
        static const QRegularExpression validType(QStringLiteral("^[a-z][a-z0-9-]*$"));
        static const QRegularExpression invalidScope(QStringLiteral("[()]"));
        const QString scopeText = scope.isEmpty() ? QString() : QStringLiteral("(") + scope + QLatin1Char(')');
        const QString breaking = m_breaking->isChecked() ? QStringLiteral("!") : QString();
        const QString subject = type + scopeText + breaking + QStringLiteral(": ") + summary;
        if (!validType.match(type).hasMatch()) {
            guidance = i18n("Enter a type using lowercase letters, digits, or hyphens, starting with a letter.");
        } else if (invalidScope.match(scope).hasMatch()) {
            guidance = i18n("Remove parentheses from the scope.");
        } else if (summary.isEmpty()) {
            guidance = i18n("Enter a summary.");
        } else {
            valid = true;
            if (subject.size() > 72) {
                guidance = i18n("The subject is longer than 72 characters.");
            }
        }
        QStringList sections{subject};
        for (auto *edit : {m_body, m_footer}) {
            const QString section = edit->toPlainText().trimmed();
            if (!section.isEmpty()) {
                sections.append(section);
            }
        }
        message = sections.join(QStringLiteral("\n\n"));
    } else {
        message = m_freeForm->toPlainText();
        valid = !message.trimmed().isEmpty();
    }

    m_guidance->setText(m_submitting ? i18n("Committing staged changes…") : guidance);
    m_guidance->setVisible(!m_guidance->text().isEmpty());
    if (m_preview->toPlainText() != message) {
        m_preview->setPlainText(message);
    }
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(valid && !m_submitting);
}
}
