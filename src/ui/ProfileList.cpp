#include "ui/ProfileList.h"

#include "core/DriverState.h"
#include "core/ProfileController.h"
#include "core/ProfileDrafts.h"
#include "core/ProfileStore.h"
#include "ui/Glyph.h"

#include <QHelpEvent>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace coreliquid {

namespace {

    constexpr int kIdRole = Qt::UserRole; ///< Empty for a header
    constexpr int kActiveRole = Qt::UserRole + 1;
    constexpr int kUnsavedRole = Qt::UserRole + 2;

    bool isHeader(const QModelIndex &index)
    {
        return index.data(kIdRole).toString().isEmpty();
    }

    QFont headerFont(const QFont &font)
    {
        QFont header = scaledFont(font, 0.85);
        header.setBold(true);
        header.setCapitalization(QFont::AllUppercase);
        header.setLetterSpacing(QFont::PercentageSpacing, 106);
        return header;
    }

    QFont rowFont(const QStyleOptionViewItem &option, const QModelIndex &index)
    {
        QFont font = option.font;
        if (index.data(kActiveRole).toBool())
            font.setBold(true);
        return font;
    }

    /// Where the name goes. The mark of the active profile has its place on the left, and
    /// the one of unsaved changes on the right.
    QRect nameRect(const QStyleOptionViewItem &option)
    {
        const int mark = option.fontMetrics.height();
        return option.rect.adjusted(mark + 18, 0, -mark - 6, 0);
    }

    class RowDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            const int text = option.fontMetrics.height();
            if (!isHeader(index))
                return { 0, text + 14 };
            return { 0, text + (index.row() == 0 ? 8 : 22) };
        }

        void paint(QPainter *painter, const QStyleOptionViewItem &option,
            const QModelIndex &index) const override
        {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            const QString text = index.data().toString();
            if (isHeader(index)) {
                painter->setFont(headerFont(option.font));
                painter->setPen(colors().mutedText);
                painter->drawText(option.rect.adjusted(10, 0, 0, -4),
                    Qt::AlignLeft | Qt::AlignBottom,
                    painter->fontMetrics().elidedText(
                        text, Qt::ElideRight, option.rect.width() - 10));
            }
            else {
                paintBackground(*painter, option);
                if (index.data(kActiveRole).toBool()) {
                    const int size = option.fontMetrics.height();
                    paintGlyph(*painter, Glyph::Check,
                        QRectF(option.rect.left() + 11, option.rect.center().y() - size / 2.0 + 0.5,
                            size, size)
                            .adjusted(1, 1, -1, -1),
                        colors().accent);
                }
                if (index.data(kUnsavedRole).toBool()) {
                    const int size = option.fontMetrics.height();
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(colors().text);
                    painter->drawEllipse(QPointF(option.rect.right() - 6 - size / 2.0,
                                             option.rect.center().y() + 0.5),
                        size / 5.0, size / 5.0);
                }
                painter->setFont(rowFont(option, index));
                painter->setPen(colors().text);
                const QRect name = nameRect(option);
                painter->drawText(name, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                    painter->fontMetrics().elidedText(text, Qt::ElideRight, name.width()));
            }
            painter->restore();
        }

        bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
            const QStyleOptionViewItem &option, const QModelIndex &index) override
        {
            const QFontMetrics metrics(rowFont(option, index));
            const bool elided
                = metrics.horizontalAdvance(index.data().toString()) > nameRect(option).width();
            return elided && QStyledItemDelegate::helpEvent(event, view, option, index);
        }

    private:
        static void paintBackground(QPainter &painter, const QStyleOptionViewItem &option)
        {
            const QRectF row = QRectF(option.rect).adjusted(1, 2, -1, -2);
            const bool selected = option.state & QStyle::State_Selected;
            painter.setPen(Qt::NoPen);
            if (selected || option.state & QStyle::State_MouseOver) {
                painter.setBrush(selected ? colors().selection : colors().button);
                painter.drawRoundedRect(row, 7, 7);
            }
            if (selected) {
                painter.setBrush(colors().accent);
                painter.drawRoundedRect(
                    QRectF(row.left() + 4, row.top() + 6, 3, row.height() - 12), 1.5, 1.5);
            }
            if (option.state & QStyle::State_HasFocus) {
                painter.setPen(QPen(colors().accent, 2));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(row.adjusted(1, 1, -1, -1), 6, 6);
            }
        }
    };

    /// Headers are disabled, so arrow keys skip them already, but Home and Page Up would
    /// aim at one and then do nothing.
    class GroupedList : public QListWidget {
    public:
        using QListWidget::QListWidget;

        /// Brings the heading along with the first profile of a group.
        void scrollTo(const QModelIndex &index, ScrollHint hint) override
        {
            const QModelIndex above = index.siblingAtRow(index.row() - 1);
            if (above.isValid() && isHeader(above))
                QListWidget::scrollTo(above, hint);
            QListWidget::scrollTo(index, hint);
        }

    protected:
        QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override
        {
            QModelIndex index = QListWidget::moveCursor(action, modifiers);
            while (index.isValid() && !(index.flags() & Qt::ItemIsEnabled))
                index = index.siblingAtRow(index.row() + 1);
            return index;
        }
    };

} // namespace

ProfileList::ProfileList(DriverState *driver, ProfileStore *store, ProfileDrafts *drafts,
    ProfileController *controller, QWidget *parent)
    : QFrame(parent)
    , m_driver(driver)
    , m_store(store)
    , m_drafts(drafts)
    , m_controller(controller)
    , m_list(new GroupedList(this))
    , m_new(new QPushButton(glyphIcon(Glyph::Plus), tr("New profile"), this))
{
    setFocusProxy(m_list);
    setProperty("tone", QStringLiteral("card"));
    ensurePolished();
    setFixedWidth(fontMetrics().averageCharWidth() * 24 + 60);

    m_list->setAccessibleName(tr("Profiles"));
    m_list->setItemDelegate(new RowDelegate(m_list));
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->viewport()->setAttribute(Qt::WA_Hover);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] {
        if (m_rebuilding)
            return;
        m_selectActive = false;
        emit selectionChanged(selectedId());
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this,
        [this] { emit applyRequested(selectedId()); });
    m_new->setIconSize({ fontMetrics().height() - 2, fontMetrics().height() - 2 });
    connect(m_new, &QPushButton::clicked, this, &ProfileList::newRequested);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 12, 10, 12);
    layout->setSpacing(10);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_new);

    connect(driver, &DriverState::capsChanged, this, &ProfileList::refreshNew);
    connect(driver, &DriverState::healthChanged, this, &ProfileList::refreshNew);
    connect(store, &ProfileStore::changed, this, &ProfileList::rebuild);
    connect(drafts, &ProfileDrafts::idsChanged, this, &ProfileList::refreshMarks);
    connect(controller, &ProfileController::stateChanged, this, &ProfileList::rebuild);
    rebuild();
    refreshNew();
}

QString ProfileList::selectedId() const
{
    const QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(kIdRole).toString() : QString();
}

void ProfileList::select(const QString &id)
{
    for (int row = 0; row < m_list->count() && !id.isEmpty(); ++row) {
        if (m_list->item(row)->data(kIdRole).toString() == id)
            m_list->setCurrentRow(row);
    }
}

void ProfileList::addHeader(const QString &text)
{
    auto *item = new QListWidgetItem(text, m_list);
    item->setFlags(Qt::NoItemFlags);
}

void ProfileList::rebuild()
{
    const QString before = selectedId();
    const QString active = m_controller->activeId();
    const QString selected = m_selectActive && !active.isEmpty() ? active : before;
    m_selectActive = m_selectActive && active.isEmpty();

    m_rebuilding = true;
    m_list->clear();
    addHeader(tr("Built-in"));
    int row = m_list->count();
    bool customStarted = false;
    const QVector<Profile> profiles = m_store->profiles();
    for (const Profile &profile : profiles) {
        if (profile.isCustom() && !customStarted) {
            addHeader(tr("My profiles"));
            customStarted = true;
        }
        auto *item = new QListWidgetItem(profile.name, m_list);
        item->setData(kIdRole, profile.id);
        // Shown only where the name doesn't fit, and wrapped only as rich text
        item->setToolTip(QStringLiteral("<span>%1</span>").arg(profile.name.toHtmlEscaped()));
        if (profile.id == selected)
            row = m_list->count() - 1;
    }
    refreshMarks();
    m_list->setCurrentRow(row);
    m_rebuilding = false;

    if (selectedId() != before)
        emit selectionChanged(selectedId());
}

void ProfileList::refreshMarks()
{
    const QString active = m_controller->activeId();
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem *item = m_list->item(row);
        const QString id = item->data(kIdRole).toString();
        if (id.isEmpty())
            continue;
        const bool isActive = id == active;
        const bool isUnsaved = m_drafts->has(id);
        item->setData(kActiveRole, isActive);
        item->setData(kUnsavedRole, isUnsaved);
        QString spoken = item->text();
        if (isActive)
            spoken = tr("%1, active").arg(spoken);
        if (isUnsaved)
            spoken = tr("%1, unsaved changes").arg(spoken);
        item->setData(Qt::AccessibleTextRole, spoken);
    }
}

void ProfileList::refreshNew()
{
    const bool supported = m_driver->caps().curves;
    m_new->setEnabled(supported);
    m_new->setToolTip(supported || !m_driver->isConnected()
            ? QString()
            : tr("The installed driver does not support custom fan curves."));
}

} // namespace coreliquid
