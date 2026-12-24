#include "core/Protocol.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QRegularExpression>

namespace coreliquid {

namespace {

    std::optional<int> intField(const QString &answer, const QString &key)
    {
        const QRegularExpression field(QStringLiteral("(?:^|\\s)%1=(-?\\d+)").arg(key));
        const QRegularExpressionMatch match = field.match(answer);
        if (!match.hasMatch())
            return std::nullopt;
        return match.captured(1).toInt();
    }

    QString textField(const QString &answer, const QString &key)
    {
        const QRegularExpression field(QStringLiteral("(?:^|\\s)%1=(\\S+)").arg(key));
        return field.match(answer).captured(1);
    }

    bool isKnownMode(int value)
    {
        return value >= static_cast<int>(Mode::Silent) && value <= static_cast<int>(Mode::Smart);
    }

} // namespace

std::optional<DriverStatus> parseStatus(const QString &answer)
{
    const std::optional<int> mode = intField(answer, QStringLiteral("mode"));
    if (!answer.startsWith(QLatin1String("OK")) || !mode || !isKnownMode(*mode))
        return std::nullopt;

    DriverStatus status;
    status.mode = static_cast<Mode>(*mode);
    // interface.md section 4: temp=0 means no reading, not 0 degrees
    const std::optional<int> temperature = intField(answer, QStringLiteral("temp"));
    if (temperature && *temperature != 0)
        status.temperature = temperature;

    status.coolerConnected = intField(answer, QStringLiteral("aio")) != 0;
    status.sensorWorking = intField(answer, QStringLiteral("sensor")) != 0;

    const std::optional<int> pump = intField(answer, QStringLiteral("pump"));
    const std::optional<int> fan1 = intField(answer, QStringLiteral("fan1"));
    const std::optional<int> fan2 = intField(answer, QStringLiteral("fan2"));
    const std::optional<int> fan3 = intField(answer, QStringLiteral("fan3"));
    const std::optional<int> waterblock = intField(answer, QStringLiteral("wbfan"));
    if (pump && fan1 && fan2 && fan3 && waterblock)
        status.speeds = FanSpeeds { *pump, *fan1, *fan2, *fan3, *waterblock };

    if (status.mode == Mode::Customize) {
        const QString id = textField(answer, QStringLiteral("profile"));
        if (isValidProfileId(id))
            status.profileId = id;
    }
    return status;
}

std::optional<StoredProfile> parseStoredProfile(const QString &answer)
{
    if (!answer.startsWith(QLatin1String("OK")))
        return std::nullopt;
    const QString id = textField(answer, QStringLiteral("id"));
    const std::optional<Curve> radiator = parseCurve(textField(answer, QStringLiteral("radiator")));
    const std::optional<Curve> waterblock
        = parseCurve(textField(answer, QStringLiteral("waterblock")));
    const std::optional<Curve> pump = parseCurve(textField(answer, QStringLiteral("pump")));
    if (!isValidProfileId(id) || !radiator || !waterblock || !pump)
        return std::nullopt;
    return StoredProfile { id, { *radiator, *waterblock, *pump } };
}

bool isValidProfileId(const QString &id)
{
    static const QRegularExpression valid(QStringLiteral("\\A[A-Za-z0-9_-]{1,36}\\z"));
    return valid.match(id).hasMatch();
}

DriverCaps parseCaps(const QString &answer)
{
    DriverCaps caps;
    if (!answer.startsWith(QLatin1String("OK")))
        return caps;

    caps.version = intField(answer, QStringLiteral("version")).value_or(caps.version);
    caps.curves = intField(answer, QStringLiteral("curves")).value_or(0) != 0;
    caps.rpm = intField(answer, QStringLiteral("rpm")).value_or(0) != 0;

    static const QRegularExpression modesField(QStringLiteral("(?:^|\\s)modes=([\\d,]+)"));
    const QRegularExpressionMatch match = modesField.match(answer);
    if (match.hasMatch()) {
        caps.modes.clear();
        for (const QString &value : match.captured(1).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            if (isKnownMode(value.toInt()))
                caps.modes.append(static_cast<Mode>(value.toInt()));
        }
    }
    return caps;
}

QVector<Mode> settableModes()
{
    return { Mode::Silent, Mode::Balance, Mode::Game, Mode::Default, Mode::Smart };
}

bool isSettable(Mode mode)
{
    return settableModes().contains(mode);
}

QString modeName(Mode mode)
{
    switch (mode) {
    case Mode::Silent:
        return QCoreApplication::translate("Mode", "Silent");
    case Mode::Balance:
        return QCoreApplication::translate("Mode", "Balance");
    case Mode::Game:
        return QCoreApplication::translate("Mode", "Game");
    case Mode::Customize:
        return QCoreApplication::translate("Mode", "Customize");
    case Mode::Default:
        return QCoreApplication::translate("Mode", "Default");
    case Mode::Smart:
        return QCoreApplication::translate("Mode", "Smart");
    }
    return QCoreApplication::translate("Mode", "Mode %1").arg(static_cast<int>(mode));
}

QString modeCommand(Mode mode)
{
    return QStringLiteral("MODE %1").arg(static_cast<int>(mode));
}

QString profileCommand(const QString &id, const FanCurves &curves)
{
    return QStringLiteral("PROFILE %1 %2 %3 %4")
        .arg(id, serializeCurve(curves.radiator), serializeCurve(curves.waterblock),
            serializeCurve(curves.pump));
}

bool isUnsaved(const QString &answer)
{
    return answer.startsWith(QLatin1String("OK")) && intField(answer, QStringLiteral("saved")) == 0;
}

bool isCoolerGone(const QString &answer)
{
    return answer == QLatin1String("ERR cooler not connected");
}

bool isCurvesUnsupported(const QString &answer)
{
    return answer == QLatin1String("ERR curves unsupported");
}

QString socketPath()
{
    const QByteArray fromEnv = qgetenv(kSocketPathEnvVar);
    return fromEnv.isEmpty() ? QString::fromLatin1(kDefaultSocketPath)
                             : QString::fromLocal8Bit(fromEnv);
}

} // namespace coreliquid
