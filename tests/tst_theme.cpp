// The colours: enough contrast in both sets, and following the desktop.

#include "ui/Theme.h"

#include <QApplication>
#include <QPalette>
#include <QRegularExpression>
#include <QStyleHints>
#include <QTest>

#include <cmath>

using namespace coreliquid;

namespace {

// WCAG 2.2, "relative luminance" and "contrast ratio"
double luminance(const QColor &color)
{
    const auto linear = [](double value) {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
        + 0.0722 * linear(color.blueF());
}

double contrast(const QColor &a, const QColor &b)
{
    const double x = luminance(a);
    const double y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

constexpr double kText = 4.5;
constexpr double kGraphics = 3.0;

using Role = QColor Colors::*;

} // namespace

class TestTheme : public QObject {
    Q_OBJECT

private slots:
    void contrastFormulaMatchesKnownValues()
    {
        QCOMPARE(qRound(contrast(Qt::black, Qt::white) * 100), 2100);
        // The well-known lightest grey that passes on white
        QCOMPARE(qRound(contrast(QColor(0x76, 0x76, 0x76), Qt::white) * 100), 454);
    }

    void everyPairInUseHasEnoughContrast_data()
    {
        QTest::addColumn<int>("foreground");
        QTest::addColumn<int>("background");
        QTest::addColumn<double>("minimum");

        const struct {
            const char *name;
            Role foreground;
            Role background;
            double minimum;
        } pairs[] = {
            { "text in dialogs", &Colors::text, &Colors::window, kText },
            { "text on cards", &Colors::text, &Colors::card, kText },
            { "captions on cards", &Colors::mutedText, &Colors::card, kText },
            { "captions in dialogs", &Colors::mutedText, &Colors::window, kText },
            { "selected row", &Colors::text, &Colors::selection, kText },
            { "numbers in a chart", &Colors::mutedText, &Colors::card, kText },
            { "note in a chart's shaded area", &Colors::mutedText, &Colors::forbidden, kText },
            { "button", &Colors::text, &Colors::button, kText },
            { "button under the mouse", &Colors::text, &Colors::buttonHover, kText },
            { "disabled button", &Colors::mutedText, &Colors::button, kText },
            { "main button", &Colors::onAccent, &Colors::accentFill, kText },
            { "main button under the mouse", &Colors::onAccent, &Colors::accentFillHover, kText },
            { "serious problem", &Colors::text, &Colors::criticalFill, kText },
            { "warning", &Colors::text, &Colors::warningFill, kText },
            { "urgent problem", &Colors::onUrgent, &Colors::urgentFill, kText },

            { "focus on cards", &Colors::accent, &Colors::card, kGraphics },
            { "focus in dialogs", &Colors::accent, &Colors::window, kGraphics },
            { "focus on a button", &Colors::accent, &Colors::button, kGraphics },
            { "focus on the selected row", &Colors::accent, &Colors::selection, kGraphics },
            { "focus in a serious problem", &Colors::accent, &Colors::criticalFill, kGraphics },
            { "focus in a warning", &Colors::accent, &Colors::warningFill, kGraphics },
            { "focus on the main button", &Colors::text, &Colors::accentFill, kGraphics },
            { "main button on cards", &Colors::accentFill, &Colors::card, kGraphics },
            { "main button in dialogs", &Colors::accentFill, &Colors::window, kGraphics },
            { "icon of a serious problem", &Colors::critical, &Colors::criticalFill, kGraphics },
            { "frame of an urgent problem", &Colors::critical, &Colors::window, kGraphics },
            { "icon of a warning", &Colors::warning, &Colors::warningFill, kGraphics },
            { "curve in a chart", &Colors::accent, &Colors::card, kGraphics },
            { "curve at the shaded area", &Colors::accent, &Colors::forbidden, kGraphics },
            { "other curves in a chart", &Colors::inputBorder, &Colors::card, kGraphics },
            { "other curves in the shaded area", &Colors::inputBorder, &Colors::forbidden,
                kGraphics },
            { "current temperature in the shaded area", &Colors::text, &Colors::forbidden,
                kGraphics },
            { "line of the selected choice", &Colors::accent, &Colors::selection, kGraphics },
            { "line of another choice", &Colors::mutedText, &Colors::button, kGraphics },
            { "line of a choice under the mouse", &Colors::mutedText, &Colors::buttonHover,
                kGraphics },
            { "frame of the selected choice", &Colors::inputBorder, &Colors::card, kGraphics },
            { "text field on cards", &Colors::inputBorder, &Colors::card, kGraphics },
            { "text field in dialogs", &Colors::inputBorder, &Colors::window, kGraphics },
            { "text field in a problem", &Colors::inputBorder, &Colors::criticalFill, kGraphics },
        };
        const struct {
            const char *name;
            const Colors &colors;
        } sets[] = { { "light", lightColors() }, { "dark", darkColors() } };
        for (const auto &set : sets) {
            for (const auto &pair : pairs)
                QTest::addRow("%s: %s", set.name, pair.name)
                    << static_cast<int>((set.colors.*pair.foreground).rgb())
                    << static_cast<int>((set.colors.*pair.background).rgb()) << pair.minimum;
        }
    }

    void everyPairInUseHasEnoughContrast()
    {
        QFETCH(int, foreground);
        QFETCH(int, background);
        QFETCH(double, minimum);
        const double actual = contrast(QColor::fromRgb(static_cast<QRgb>(foreground)),
            QColor::fromRgb(static_cast<QRgb>(background)));
        QVERIFY2(actual >= minimum, qPrintable(QStringLiteral("%1:1").arg(actual, 0, 'f', 2)));
    }

    void paletteLeavesNothingToTheDesktop()
    {
        for (const Colors *set : { &lightColors(), &darkColors() }) {
            const QPalette palette = paletteFor(*set);
            for (int group = 0; group < QPalette::NColorGroups; ++group) {
                const auto in = static_cast<QPalette::ColorGroup>(group);
                for (int role = 0; role < QPalette::NColorRoles; ++role) {
                    if (role != QPalette::NoRole)
                        QVERIFY2(palette.isBrushSet(in, static_cast<QPalette::ColorRole>(role)),
                            qPrintable(QString::number(role)));
                }
                const auto readable = [&](QPalette::ColorRole text, QPalette::ColorRole base) {
                    return contrast(palette.color(in, text), palette.color(in, base)) >= kText;
                };
                QVERIFY(readable(QPalette::WindowText, QPalette::Window));
                QVERIFY(readable(QPalette::Text, QPalette::Base));
                QVERIFY(readable(QPalette::Text, QPalette::AlternateBase));
                QVERIFY(readable(QPalette::PlaceholderText, QPalette::Base));
                QVERIFY(readable(QPalette::ButtonText, QPalette::Button));
                QVERIFY(readable(QPalette::HighlightedText, QPalette::Highlight));
                QVERIFY(readable(QPalette::ToolTipText, QPalette::ToolTipBase));
                QVERIFY(readable(QPalette::Link, QPalette::Base));
            }
        }
    }

    void styleSheetHasEveryColourFilledIn()
    {
        for (const Colors *set : { &lightColors(), &darkColors() }) {
            const QString sheet = styleSheetFor(*set);
            QVERIFY(sheet.contains(set->card.name()));
            QVERIFY(!sheet.contains(QLatin1Char('@')));
        }
    }

    void followsTheDesktopWhileRunning()
    {
        Theme theme;
        QStyleHints *hints = QGuiApplication::styleHints();
        for (const Colors *set : { &darkColors(), &lightColors(), &darkColors() }) {
            emit hints->colorSchemeChanged(
                set == &darkColors() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
            QCOMPARE(colors().window, set->window);
            QCOMPARE(QApplication::palette().color(QPalette::Window), set->window);
            QCOMPARE(QApplication::palette().color(QPalette::WindowText), set->text);
            QCOMPARE(qApp->styleSheet(), styleSheetFor(*set));
        }
    }
};

QTEST_MAIN(TestTheme)
#include "tst_theme.moc"
