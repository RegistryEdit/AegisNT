#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QVector>
#include <functional>

namespace AegisNT::Chat {

struct Identity {
    QString Name;
    QString Title;
    QString DisplayName() const;
};

// 协议中的身份格式为 [头衔]用户名；路由始终使用完整用户名。
Identity ParseIdentity(const QString &DisplayName);

struct Message {
    Identity Sender;
    QString Content;
    QDateTime ReceivedAt;
    bool Own = false;
    bool Notice = false;
};

struct Conversation {
    Identity Peer;
    QVector<Message> Messages;
    QString Draft;
    QString Preview;
    int Unread = 0;
    bool Online = false;
    quint64 MessageRevision = 0;
};

class Session final : public QObject {
public:
    explicit Session(QObject *Parent = nullptr);
    ~Session() override;

    std::function<void()> OnChanged;
    std::function<void(const QString &)> OnError;
    std::function<void(const QString &)> OnLocalTitleChanged;

    void SetEndpoint(const QString &Host, quint16 Port);
    void SetLocalUser(const Identity &User, int Type, bool LoggedIn);
    void Connect();
    void Disconnect();
    void SetAutoReconnect(bool Enabled);
    bool AutoReconnect() const { return ReconnectEnabled; }
    bool IsConnected() const;
    bool IsLoggedIn() const { return LoggedIn; }
    bool IsConnecting() const;
    const Identity &LocalUser() const { return Local; }
    QString Endpoint() const;
    int OnlineCount() const { return OnlineUsers; }
    const QVector<Conversation> &Conversations() const { return Chats; }
    int CurrentIndex() const { return Selected; }
    const Conversation &Current() const { return Chats[Selected]; }
    void Select(int Index);
    void SetViewActive(bool Active);
    void SetDraft(const QString &Text);
    bool SendChatMessage(const QString &Text);
    void UpdateUserTitle(const QString &Name, const QString &Title);
    quint64 Revision() const { return ChangeRevision; }
    quint64 HistoryGeneration() const { return HistoryEpoch; }

private:
    void Changed();
    void Error(const QString &Text);
    void ReadFrames();
    void QueryOnlineUsers();
    void SendIdentity();
    bool SendFrame(quint32 Type, const void *Payload, qsizetype Size);
    void ScheduleRetry();
    int FindOrCreate(const Identity &Peer);
    void Append(int Index, Message Value);

    QTcpSocket Socket;
    QTimer ConnectTimeout;
    QTimer RetryTimer;
    QTimer OnlineTimer;
    QByteArray ReceiveBuffer;
    QVector<Conversation> Chats;
    Identity Local;
    QString Host = QStringLiteral("127.0.0.1");
    quint16 Port = 1145;
    int UserType = 0;
    int Selected = 0;
    int OnlineUsers = 0;
    int RetryCount = 0;
    qint32 LastMessageId = 0;
    quint64 ChangeRevision = 0;
    quint64 HistoryEpoch = 0;
    bool LoggedIn = false;
    bool UserDisconnected = true;
    bool ReconnectEnabled = false;
    bool ViewActive = false;
};

} // 命名空间 AegisNT::Chat
