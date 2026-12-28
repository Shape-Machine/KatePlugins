// SPDX-License-Identifier: GPL-2.0-or-later

#include "diffwidget.h"

#include <KColorScheme>
#include <KLocalizedString>
#include <KToolBar>

#include <QActionGroup>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTextBlock>
#include <QVBoxLayout>

namespace GitGracious
{
namespace
{
class DiffCaption final : public QLabel
{
public:
    DiffCaption(const QString &caption, QWidget *parent)
        : QLabel(parent)
        , m_caption(caption)
    {
        setTextFormat(Qt::PlainText);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
        setAccessibleName(caption);
        setToolTip(caption);
        setContentsMargins(6, 0, 6, 0);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setText(caption);
    }

    QSize minimumSizeHint() const override
    {
        return {0, QLabel::minimumSizeHint().height()};
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        setText(fontMetrics().elidedText(m_caption, Qt::ElideMiddle, contentsRect().width()));
    }

private:
    const QString m_caption;
};

enum class LineKind { Context, Removed, Added, Metadata };

struct Line {
    QString text;
    LineKind kind = LineKind::Context;
};

struct SideBySide {
    QList<Line> before;
    QList<Line> after;
    bool hasHunks = false;
};

QString numbered(int number, const QString &text)
{
    return QString::number(number).rightJustified(5) + QStringLiteral("  ") + text;
}

SideBySide alignHunks(const QStringList &lines)
{
    static const QRegularExpression hunk(QStringLiteral(R"(^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@)"));
    SideBySide diff;
    QList<Line> removed;
    QList<Line> added;
    const auto flushChanges = [&] {
        const auto count = qMax(removed.size(), added.size());
        removed.resize(count);
        added.resize(count);
        diff.before.append(removed);
        diff.after.append(added);
        removed.clear();
        added.clear();
    };

    bool inHunk = false;
    int before = 0;
    int after = 0;
    LineKind previous = LineKind::Context;
    for (const auto &line : lines) {
        if (line.startsWith(QLatin1String("@@ "))) {
            const auto match = hunk.match(line);
            inHunk = match.hasMatch();
            if (inHunk) {
                before = match.captured(1).toInt();
                after = match.captured(2).toInt();
                diff.hasHunks = true;
            }
        } else if (line.startsWith(QLatin1String("diff --"))) {
            inHunk = false;
        }

        const auto prefix = line.isEmpty() ? QChar() : line.at(0);
        if (inHunk && prefix == QLatin1Char('-')) {
            previous = LineKind::Removed;
            removed.append(Line{numbered(before++, line.mid(1)), previous});
        } else if (inHunk && prefix == QLatin1Char('+')) {
            previous = LineKind::Added;
            added.append(Line{numbered(after++, line.mid(1)), previous});
        } else if (inHunk && prefix == QLatin1Char(' ')) {
            flushChanges();
            previous = LineKind::Context;
            diff.before.append(Line{numbered(before++, line.mid(1))});
            diff.after.append(Line{numbered(after++, line.mid(1))});
        } else if (inHunk && prefix == QLatin1Char('\\') && previous != LineKind::Context) {
            auto &side = previous == LineKind::Removed ? removed : added;
            side.append(Line{line, LineKind::Metadata});
        } else {
            flushChanges();
            diff.before.append(Line{line, LineKind::Metadata});
            diff.after.append(Line{line, LineKind::Metadata});
        }
    }
    flushChanges();
    return diff;
}

QList<Line> unifiedLines(const QStringList &lines)
{
    QList<Line> result;
    bool inHunk = false;
    for (const auto &line : lines) {
        if (line.startsWith(QLatin1String("@@ "))) {
            inHunk = true;
        } else if (line.startsWith(QLatin1String("diff --"))) {
            inHunk = false;
        }
        const bool removed = inHunk && line.startsWith(QLatin1Char('-'));
        const bool added = inHunk && line.startsWith(QLatin1Char('+'));
        const bool context = inHunk && line.startsWith(QLatin1Char(' '));
        result.append(Line{line, removed ? LineKind::Removed : added ? LineKind::Added : context ? LineKind::Context : LineKind::Metadata});
    }
    return result;
}

void setLines(QPlainTextEdit *editor, const QList<Line> &lines)
{
    QStringList text;
    text.reserve(lines.size());
    for (const auto &line : lines) {
        text.append(line.text);
    }
    editor->setPlainText(text.join(QLatin1Char('\n')));

    const KColorScheme colors(QPalette::Active, KColorScheme::View);
    QList<QTextEdit::ExtraSelection> marks;
    auto block = editor->document()->firstBlock();
    for (const auto &line : lines) {
        if (line.kind != LineKind::Context) {
            QTextEdit::ExtraSelection mark;
            mark.cursor = QTextCursor(block);
            if (line.kind == LineKind::Metadata) {
                mark.cursor.select(QTextCursor::LineUnderCursor);
                mark.format.setForeground(colors.foreground(KColorScheme::InactiveText));
            } else {
                mark.format.setProperty(QTextFormat::FullWidthSelection, true);
                mark.format.setBackground(colors.background(line.kind == LineKind::Added ? KColorScheme::PositiveBackground
                                                                                          : KColorScheme::NegativeBackground));
            }
            marks.append(mark);
        }
        block = block.next();
    }
    editor->setExtraSelections(marks);
}

QPlainTextEdit *makeEditor(const QString &name, QWidget *parent)
{
    auto *editor = new QPlainTextEdit(parent);
    editor->setAccessibleName(name);
    editor->setReadOnly(true);
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return editor;
}

QPlainTextEdit *addPane(QSplitter *splitter, const QString &name)
{
    auto *pane = new QWidget;
    auto *layout = new QVBoxLayout(pane);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *label = new QLabel(name, pane);
    label->setContentsMargins(6, 2, 6, 2);
    layout->addWidget(label);
    auto *editor = makeEditor(name, pane);
    layout->addWidget(editor, 1);
    splitter->addWidget(pane);
    return editor;
}
}

DiffWidget::DiffWidget(const QString &title, const QString &path, const QString &comparison)
{
    setWindowTitle(title);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("text-x-patch")));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *toolbar = new KToolBar(this);
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->setContextMenuPolicy(Qt::NoContextMenu);
    toolbar->layout()->setContentsMargins(0, 0, 0, 0);
    const int iconSize = style()->pixelMetric(QStyle::PM_ButtonIconSize, nullptr, this);
    toolbar->setIconSize(QSize(iconSize, iconSize));
    auto *modes = new QActionGroup(toolbar);
    auto *sideBySide = toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-split-left-right")), i18n("Side by Side"));
    auto *unified = toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-list-text")), i18n("Unified"));
    for (auto *mode : {sideBySide, unified}) {
        mode->setCheckable(true);
        modes->addAction(mode);
    }
    sideBySide->setChecked(true);
    connect(modes, &QActionGroup::triggered, this, [this, sideBySide](QAction *mode) {
        m_sideBySide = mode == sideBySide;
        updateView();
        setFocus();
    });
    toolbar->addWidget(new DiffCaption(i18n("%1 — %2", path, comparison), toolbar));
    layout->addWidget(toolbar);

    m_pages = new QStackedWidget(this);
    auto *splitter = new QSplitter(Qt::Horizontal, m_pages);
    splitter->setChildrenCollapsible(false);
    m_before = addPane(splitter, i18n("Before"));
    m_after = addPane(splitter, i18n("After"));
    m_before->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_after->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    connect(m_before->verticalScrollBar(), &QScrollBar::valueChanged, m_after->verticalScrollBar(), &QScrollBar::setValue);
    connect(m_after->verticalScrollBar(), &QScrollBar::valueChanged, m_before->verticalScrollBar(), &QScrollBar::setValue);
    m_pages->addWidget(splitter);
    m_unified = makeEditor(i18n("Unified diff"), m_pages);
    m_pages->addWidget(m_unified);
    layout->addWidget(m_pages, 1);
}

void DiffWidget::setDiff(const QByteArray &output)
{
    const QString text = QString::fromUtf8(output);
    auto lines = text.split(QLatin1Char('\n'));
    if (lines.constLast().isEmpty()) {
        lines.removeLast();
    }

    const auto diff = alignHunks(lines);
    m_hasHunks = diff.hasHunks;
    if (m_hasHunks) {
        setLines(m_before, diff.before);
        setLines(m_after, diff.after);
    }
    if (lines.isEmpty()) {
        m_unified->setPlainText(i18n("Git returned no diff."));
    } else {
        setLines(m_unified, unifiedLines(lines));
    }
    updateView();
}

void DiffWidget::updateView()
{
    const bool showSides = m_sideBySide && m_hasHunks;
    m_pages->setCurrentIndex(showSides ? 0 : 1);
    setFocusProxy(showSides ? m_after : m_unified);
}
}
