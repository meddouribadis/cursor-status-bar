// Cursor Status Bar — KDE/Linux system tray indicator for Cursor agent activity.
//
// Native C++/Qt6 port of the original PyQt5 tray. Polls
// ~/.cursor/statusbar/state.json plus per-session files under sessions.d/
// (written by the Cursor hooks) and shows:
//   - Animated spark glyph while an agent is thinking or using a tool
//   - Yellow dot when an agent is awaiting permission
//   - Static spark when idle / done
//   - A live list of every active agent in the context menu
//   - Live elapsed timer baked into the icon / tooltip
//
// Left-click opens the most recently active agent's project in Cursor.

#include <QApplication>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QFont>
#include <QFontMetrics>
#include <QColor>
#include <QBrush>
#include <QPen>
#include <QTimer>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QDateTime>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QVector>
#include <QList>

#include <algorithm>
#include <cmath>

namespace {
const QColor BRAND(0xD9, 0x77, 0x57);   // #d97757  Anthropic Orange
const QColor AMBER(0xF2, 0xBA, 0x2D);   // permission yellow

constexpr int ICON_SIZE = 22;           // system tray icon pixels
constexpr int ANIM_FPS = 5;             // glyph changes per second

// If state hasn't been updated in this many seconds, treat as idle.
constexpr double STALE_THINKING_S = 120;   // 2 minutes
constexpr double STALE_TOOL_S = 600;       // 10 minutes

constexpr double PI = 3.14159265358979323846;

double numField(const QJsonObject &o, const char *key) {
    return o.value(QLatin1String(key)).toDouble(0);
}
}  // namespace

class StatusTray : public QSystemTrayIcon {
public:
    StatusTray() {
        const QString home = QDir::homePath();
        m_statePath = home + "/.cursor/statusbar/state.json";
        m_sessDir = home + "/.cursor/statusbar/sessions.d";

        m_glyphs = {
            QString::fromUtf8("\u273B"), QString::fromUtf8("\u273D"),
            QString::fromUtf8("\u2736"), QString::fromUtf8("\u2733"),
            QString::fromUtf8("\u2722"),
        };

        buildMenu();
        setIcon(sparkIcon(BRAND));
        setToolTip(QStringLiteral("Cursor Status Bar"));
        setVisible(true);

        // Left-click opens the active agent's project in Cursor.
        connect(this, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
                    if (reason == QSystemTrayIcon::Trigger)
                        openActiveAgent();
                });

        m_poll = new QTimer(this);
        connect(m_poll, &QTimer::timeout, this, [this] { tick(); });
        m_poll->start(400);

        m_anim = new QTimer(this);
        connect(m_anim, &QTimer::timeout, this, [this] { step(); });

        tick();
    }

private:
    // ── menu ────────────────────────────────────────────────────────────

    void buildMenu() {
        m_menu = new QMenu();

        // Dynamic section listing every active agent, inserted before the
        // anchor separator and rebuilt by refreshAgents().
        m_agentsAnchor = new QAction(m_menu);
        m_agentsAnchor->setSeparator(true);
        m_menu->addAction(m_agentsAnchor);

        auto *openAct = new QAction(QStringLiteral("Open Cursor"), m_menu);
        connect(openAct, &QAction::triggered, this, [this] { openCursor(QString()); });
        m_menu->addAction(openAct);
        m_menu->addSeparator();

        m_timerAct = new QAction(QStringLiteral("Show timer"), m_menu);
        m_timerAct->setCheckable(true);
        m_timerAct->setChecked(m_showTimer);
        connect(m_timerAct, &QAction::triggered, this, [this] { toggleTimer(); });
        m_menu->addAction(m_timerAct);
        m_menu->addSeparator();

        auto *quitAct = new QAction(QStringLiteral("Quit Cursor Status Bar"), m_menu);
        connect(quitAct, &QAction::triggered, qApp, &QApplication::quit);
        m_menu->addAction(quitAct);

        setContextMenu(m_menu);
    }

    void openActiveAgent() {
        QString path;
        const QVector<QJsonObject> agents = activeAgents();
        if (!agents.isEmpty()) {
            QJsonObject lead = agents.first();
            for (const QJsonObject &a : agents)
                if (numField(a, "ts") > numField(lead, "ts"))
                    lead = a;
            path = lead.value(QStringLiteral("cwd")).toString();
        }
        openCursor(path);
    }

    void openCursor(const QString &path) {
        QStringList args;
        if (!path.isEmpty())
            args << path;
        QProcess::startDetached(QStringLiteral("cursor"), args);
    }

    void toggleTimer() {
        m_showTimer = !m_showTimer;
        m_timerAct->setChecked(m_showTimer);
        renderActive();
    }

    // ── active agents ───────────────────────────────────────────────────

    QVector<QJsonObject> activeAgents() const {
        QVector<QJsonObject> agents;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QDir dir(m_sessDir);
        const QStringList files =
            dir.entryList(QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        for (const QString &name : files) {
            QFile f(dir.filePath(name));
            if (!f.open(QIODevice::ReadOnly))
                continue;
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error != QJsonParseError::NoError || !doc.isObject())
                continue;
            const QJsonObject s = doc.object();
            const QString state = s.value(QStringLiteral("state")).toString(QStringLiteral("idle"));
            if (state == QLatin1String("idle") || state == QLatin1String("done") || state.isEmpty())
                continue;
            const double age = now - numField(s, "ts");
            const double stale = (state == QLatin1String("thinking")) ? STALE_THINKING_S : STALE_TOOL_S;
            if ((state == QLatin1String("thinking") || state == QLatin1String("tool")) && age > stale)
                continue;
            agents.append(s);
        }
        std::sort(agents.begin(), agents.end(),
                  [](const QJsonObject &a, const QJsonObject &b) {
                      return numField(a, "startedAt") < numField(b, "startedAt");
                  });
        return agents;
    }

    QString agentText(const QJsonObject &s) const {
        QString project = s.value(QStringLiteral("project")).toString();
        if (project.isEmpty())
            project = QStringLiteral("Cursor");
        QString label = s.value(QStringLiteral("label")).toString();
        if (label.isEmpty())
            label = s.value(QStringLiteral("state")).toString();
        QString text = project + QString::fromUtf8(" \u2014 ") + label;
        const double started = numField(s, "startedAt");
        if (started > 0) {
            const int secs = qMax(0, int(QDateTime::currentSecsSinceEpoch() - started));
            const int m = secs / 60, sec = secs % 60;
            text += m ? QStringLiteral("  (%1m %2s)").arg(m).arg(sec)
                      : QStringLiteral("  (%1s)").arg(sec);
        }
        return text;
    }

    void refreshAgents() {
        const QVector<QJsonObject> agents = activeAgents();
        QString sig;
        for (const QJsonObject &s : agents)
            sig += s.value(QStringLiteral("sessionId")).toString() + '|' +
                   s.value(QStringLiteral("project")).toString() + '|' +
                   s.value(QStringLiteral("state")).toString() + '\n';

        if (sig != m_agentsSig) {
            m_agentsSig = sig;
            for (QAction *a : m_agentsActions) {
                m_menu->removeAction(a);
                a->deleteLater();
            }
            m_agentsActions.clear();

            auto *header = new QAction(
                agents.isEmpty() ? QStringLiteral("No active agents")
                                 : QStringLiteral("Active agents (%1)").arg(agents.size()),
                m_menu);
            header->setEnabled(false);
            m_menu->insertAction(m_agentsAnchor, header);
            m_agentsActions.append(header);

            for (int i = 0; i < agents.size(); ++i) {
                auto *a = new QAction(m_menu);
                a->setEnabled(false);
                m_menu->insertAction(m_agentsAnchor, a);
                m_agentsActions.append(a);
            }
            m_agentsView = agents;
        }

        for (int i = 0; i < m_agentsView.size() && i + 1 < m_agentsActions.size(); ++i)
            m_agentsActions[i + 1]->setText(agentText(m_agentsView[i]));
    }

    // ── polling ─────────────────────────────────────────────────────────

    void tick() {
        QFileInfo fi(m_statePath);
        if (fi.exists()) {
            const qint64 mt = fi.lastModified().toMSecsSinceEpoch();
            if (mt != m_lastMtime) {
                m_lastMtime = mt;
                QFile f(m_statePath);
                if (f.open(QIODevice::ReadOnly)) {
                    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                    if (doc.isObject())
                        m_state = doc.object();
                }
            }
        }
        evaluate();
        refreshAgents();
    }

    void evaluate() {
        bool hasSessions = false;
        {
            QDir dir(m_sessDir);
            hasSessions = !dir.entryList(QStringList{QStringLiteral("*.json")}, QDir::Files).isEmpty();
        }
        if (hasSessions) {
            applyAgents(activeAgents());
            return;
        }

        QString state = m_state.value(QStringLiteral("state")).toString(QStringLiteral("idle"));
        QString label = m_state.value(QStringLiteral("label")).toString();
        const double started = numField(m_state, "startedAt");
        const double ts = numField(m_state, "ts");
        const double age = ts ? (QDateTime::currentSecsSinceEpoch() - ts) : 9999.0;

        const double staleLimit = (state == QLatin1String("thinking")) ? STALE_THINKING_S : STALE_TOOL_S;
        if ((state == QLatin1String("thinking") || state == QLatin1String("tool")) && age > staleLimit) {
            state = QStringLiteral("idle");
            label.clear();
        }

        if (state == QLatin1String("thinking")) {
            startAnim(label.isEmpty() ? QString::fromUtf8("Thinking\u2026") : label, started);
        } else if (state == QLatin1String("tool")) {
            startAnim(label.isEmpty() ? QString::fromUtf8("Working\u2026") : label, started);
        } else if (state == QLatin1String("permission")) {
            stopAnim();
            setIcon(dotIcon(AMBER));
            setToolTip(QStringLiteral("Awaiting permission"));
        } else if (state == QLatin1String("waiting")) {
            stopAnim();
            setIcon(sparkIcon(BRAND));
            setToolTip(label.isEmpty() ? QStringLiteral("Waiting") : label);
        } else {
            stopAnim();
            setIcon(sparkIcon(BRAND));
            setToolTip(QStringLiteral("Cursor Status Bar"));
        }
    }

    void applyAgents(const QVector<QJsonObject> &agents) {
        if (agents.isEmpty()) {
            stopAnim();
            setIcon(sparkIcon(BRAND));
            setToolTip(QStringLiteral("Cursor Status Bar"));
            return;
        }

        int perms = 0;
        for (const QJsonObject &a : agents)
            if (a.value(QStringLiteral("state")).toString() == QLatin1String("permission"))
                ++perms;
        if (perms > 0) {
            stopAnim();
            setIcon(dotIcon(AMBER));
            QString tip = QStringLiteral("Awaiting permission");
            if (perms > 1)
                tip += QStringLiteral(" (%1)").arg(perms);
            setToolTip(tip);
            return;
        }

        QVector<QJsonObject> busy;
        for (const QJsonObject &a : agents) {
            const QString st = a.value(QStringLiteral("state")).toString();
            if (st == QLatin1String("thinking") || st == QLatin1String("tool"))
                busy.append(a);
        }
        if (!busy.isEmpty()) {
            QJsonObject lead = busy.first();
            for (const QJsonObject &a : busy)
                if (numField(a, "startedAt") < numField(lead, "startedAt"))
                    lead = a;
            QString label = lead.value(QStringLiteral("label")).toString();
            if (label.isEmpty())
                label = QString::fromUtf8("Working\u2026");
            if (agents.size() > 1)
                label += QStringLiteral("  (+%1)").arg(agents.size() - 1);
            startAnim(label, numField(lead, "startedAt"));
            return;
        }

        // Only waiting agents remain.
        stopAnim();
        setIcon(sparkIcon(BRAND));
        QString label = agents.first().value(QStringLiteral("label")).toString();
        setToolTip(label.isEmpty() ? QStringLiteral("Waiting") : label);
    }

    // ── animation ───────────────────────────────────────────────────────

    void startAnim(const QString &label, double startedAt) {
        m_activeLabel = label;
        m_startedAt = startedAt;
        if (!m_animating) {
            m_anim->start(1000 / ANIM_FPS);
            m_animating = true;
        }
        renderActive();
    }

    void stopAnim() {
        if (m_animating) {
            m_anim->stop();
            m_animating = false;
        }
        m_activeLabel.clear();
        m_startedAt = 0.0;
        m_frame = 0;
    }

    void step() {
        m_frame = (m_frame + 1) % m_glyphs.size();
        renderActive();
    }

    QString elapsedStr() const {
        if (!(m_showTimer && m_startedAt > 0))
            return QString();
        const int secs = qMax(0, int(QDateTime::currentSecsSinceEpoch() - m_startedAt));
        const int m = secs / 60, s = secs % 60;
        return m ? QStringLiteral("%1m %2s").arg(m).arg(s) : QStringLiteral("%1s").arg(s);
    }

    void renderActive() {
        if (!m_animating)
            return;
        const QString elapsed = elapsedStr();
        const QString glyph = m_glyphs[m_frame];
        if (!elapsed.isEmpty())
            setIcon(glyphWithTimeIcon(glyph, BRAND, elapsed));
        else
            setIcon(glyphIcon(glyph, BRAND));
        QString tip = m_activeLabel;
        if (!elapsed.isEmpty())
            tip += "  " + elapsed;
        setToolTip(tip);
    }

    // ── icon factories ──────────────────────────────────────────────────

    QIcon glyphIcon(const QString &glyph, const QColor &color) const {
        QPixmap px(ICON_SIZE, ICON_SIZE);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        QFont font;
        font.setPixelSize(ICON_SIZE - 2);
        font.setBold(true);
        p.setFont(font);
        p.setPen(color);
        p.drawText(QRectF(0, 0, ICON_SIZE, ICON_SIZE), Qt::AlignCenter, glyph);
        p.end();
        return QIcon(px);
    }

    QIcon glyphWithTimeIcon(const QString &glyph, const QColor &color,
                            const QString &elapsed) const {
        QFont timeFont(QStringLiteral("monospace"));
        timeFont.setPixelSize(ICON_SIZE - 6);
        QFontMetrics fm(timeFont);
        const int textW = fm.horizontalAdvance(elapsed) + 4;
        const int totalW = ICON_SIZE + textW;

        QPixmap px(totalW, ICON_SIZE);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);

        QFont glyphFont;
        glyphFont.setPixelSize(ICON_SIZE - 2);
        glyphFont.setBold(true);
        p.setFont(glyphFont);
        p.setPen(color);
        p.drawText(QRectF(0, 0, ICON_SIZE, ICON_SIZE), Qt::AlignCenter, glyph);

        p.setFont(timeFont);
        p.drawText(QRectF(ICON_SIZE, 0, textW, ICON_SIZE),
                   Qt::AlignVCenter | Qt::AlignLeft, elapsed);
        p.end();
        return QIcon(px);
    }

    QIcon sparkIcon(const QColor &color) const {
        QPixmap px(ICON_SIZE, ICON_SIZE);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);

        const double cx = ICON_SIZE / 2.0, cy = cx;
        const double outer = ICON_SIZE * 0.44, inner = ICON_SIZE * 0.12;

        QPointF pts[8];
        for (int i = 0; i < 8; ++i) {
            const double r = (i % 2 == 0) ? outer : inner;
            const double ang = PI / 4 * i - PI / 4;
            pts[i] = QPointF(cx + r * std::cos(ang), cy + r * std::sin(ang));
        }
        QPainterPath path;
        path.moveTo(pts[0]);
        for (int i = 1; i < 8; ++i)
            path.lineTo(pts[i]);
        path.closeSubpath();

        p.setBrush(QBrush(color));
        p.setPen(Qt::NoPen);
        p.drawPath(path);
        p.end();
        return QIcon(px);
    }

    QIcon dotIcon(const QColor &color) const {
        QPixmap px(ICON_SIZE, ICON_SIZE);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        const double d = ICON_SIZE * 0.5;
        const double x = (ICON_SIZE - d) / 2.0;
        p.setBrush(QBrush(color));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(x, x, d, d));
        p.end();
        return QIcon(px);
    }

    // ── state ───────────────────────────────────────────────────────────

    QString m_statePath;
    QString m_sessDir;
    QStringList m_glyphs;

    QMenu *m_menu = nullptr;
    QAction *m_agentsAnchor = nullptr;
    QList<QAction *> m_agentsActions;
    QVector<QJsonObject> m_agentsView;
    QString m_agentsSig;
    QAction *m_timerAct = nullptr;
    bool m_showTimer = true;

    QJsonObject m_state;
    qint64 m_lastMtime = 0;

    int m_frame = 0;
    bool m_animating = false;
    QString m_activeLabel;
    double m_startedAt = 0.0;

    QTimer *m_poll = nullptr;
    QTimer *m_anim = nullptr;
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Cursor Status Bar"));
    QApplication::setQuitOnLastWindowClosed(false);

    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        qWarning("System tray not available.");
        return 1;
    }

    StatusTray tray;
    app.setWindowIcon(tray.icon());
    return app.exec();
}
