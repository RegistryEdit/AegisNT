#include "ChatSession.h"
#include "../../../Platform/ChatProtocol.h"
#include <algorithm>
#include <cstring>

namespace AegisNT::Chat {
namespace {
template <size_t N> QString Field(const char (&Value)[N]) {
    const char *End = static_cast<const char *>(std::memchr(Value, 0, N));
    return QString::fromUtf8(Value, End ? End - Value : N);
}
template <size_t N> void WriteField(char (&Out)[N], QString Value) {
    QByteArray Bytes = Value.toUtf8();
    while (Bytes.size() >= N && !Value.isEmpty()) {
        Value.chop(1);
        if (!Value.isEmpty() && Value.at(Value.size() - 1).isHighSurrogate()) Value.chop(1);
        Bytes = Value.toUtf8();
    }
    std::memset(Out, 0, N);
    std::memcpy(Out, Bytes.constData(), Bytes.size());
}
constexpr qsizetype MessageLimit = 2000;
}

QString Identity::DisplayName() const {
    return Title.isEmpty() ? Name : QStringLiteral("[%1]%2").arg(Title, Name);
}

Identity ParseIdentity(const QString &DisplayName) {
    if (DisplayName.startsWith('[')) {
        const qsizetype End = DisplayName.indexOf(']');
        if (End > 0 && End + 1 < DisplayName.size())
            return {DisplayName.mid(End + 1), DisplayName.mid(1, End - 1)};
    }
    return {DisplayName, {}};
}

Session::Session(QObject *Parent) : QObject(Parent) {
    Chats.push_back({{QStringLiteral("0"), {}}});
    ConnectTimeout.setSingleShot(true);
    ConnectTimeout.setInterval(10000);
    RetryTimer.setSingleShot(true);
    OnlineTimer.setInterval(2000);
    QObject::connect(&ConnectTimeout, &QTimer::timeout, this, [this] {
        Error(QStringLiteral("Connection timed out after 10 seconds."));
        Socket.abort();
        ScheduleRetry();
    });
    QObject::connect(&RetryTimer, &QTimer::timeout, this, [this] {
        if (!UserDisconnected && ReconnectEnabled && LoggedIn) Connect();
    });
    QObject::connect(&OnlineTimer, &QTimer::timeout, this, [this] { QueryOnlineUsers(); });
    QObject::connect(&Socket, &QTcpSocket::connected, this, [this] {
        ConnectTimeout.stop();
        RetryTimer.stop();
        RetryCount = 0;
        SendIdentity();
        QueryOnlineUsers();
        OnlineTimer.start();
        Changed();
    });
    QObject::connect(&Socket, &QTcpSocket::readyRead, this, [this] { ReadFrames(); });
    QObject::connect(&Socket, &QTcpSocket::stateChanged, this,
                     [this](QAbstractSocket::SocketState State) {
        if (State == QAbstractSocket::UnconnectedState) {
            ConnectTimeout.stop();
            OnlineTimer.stop();
            ReceiveBuffer.clear();
            LastMessageId = 0;
            OnlineUsers = 0;
            for (Conversation &Chat : Chats) Chat.Online = false;
            ScheduleRetry();
        }
        Changed();
    });
    QObject::connect(&Socket, &QTcpSocket::errorOccurred, this,
                     [this](QAbstractSocket::SocketError) {
        Error(Socket.errorString());
        ScheduleRetry();
    });
}

Session::~Session() {
    OnChanged = {};
    OnError = {};
    OnLocalTitleChanged = {};
    UserDisconnected = true;
    QObject::disconnect(&Socket, nullptr, this, nullptr);
    Socket.abort();
}

void Session::SetEndpoint(const QString &NewHost, quint16 NewPort) {
    Host = NewHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : NewHost.trimmed();
    Port = NewPort ? NewPort : 1145;
}

void Session::SetLocalUser(const Identity &User, int Type, bool SignedIn) {
    const bool NewAccount = Local.Name != User.Name;
    const bool TitleChanged = Local.Title != User.Title || UserType != Type;
    const bool WasConnected = !UserDisconnected;
    if (NewAccount || !SignedIn) Disconnect();
    if (NewAccount || (!SignedIn && LoggedIn)) {
        ++HistoryEpoch;
        Chats.clear();
        Chats.push_back({{QStringLiteral("0"), {}}});
        Selected = 0;
    }
    Local = User;
    UserType = Type;
    LoggedIn = SignedIn;
    if (SignedIn && NewAccount && WasConnected) Connect();
    else if (SignedIn && TitleChanged && IsConnected()) SendIdentity();
    Changed();
}

bool Session::IsConnected() const { return Socket.state() == QAbstractSocket::ConnectedState; }
bool Session::IsConnecting() const {
    return Socket.state() != QAbstractSocket::UnconnectedState && !IsConnected();
}
QString Session::Endpoint() const { return QStringLiteral("%1:%2").arg(Host).arg(Port); }

void Session::Connect() {
    if (!LoggedIn || Local.Name.isEmpty()) {
        Error(QStringLiteral("No logged-in user."));
        return;
    }
    if (Local.Name.toUtf8().size() >= ChatNameCapacity) {
        Error(QStringLiteral("User name is too long for the chat protocol."));
        return;
    }
    if (Socket.state() != QAbstractSocket::UnconnectedState) return;
    if (UserDisconnected) RetryCount = 0;
    UserDisconnected = false;
    RetryTimer.stop();
    ReceiveBuffer.clear();
    LastMessageId = 0;
    ConnectTimeout.start();
    Socket.connectToHost(Host, Port);
    Changed();
}

void Session::Disconnect() {
    UserDisconnected = true;
    RetryTimer.stop();
    ConnectTimeout.stop();
    OnlineTimer.stop();
    Socket.abort();
    ReceiveBuffer.clear();
    OnlineUsers = 0;
    for (Conversation &Chat : Chats) Chat.Online = false;
    Changed();
}

void Session::SetAutoReconnect(bool Enabled) {
    ReconnectEnabled = Enabled;
    if (!Enabled) RetryTimer.stop();
    else ScheduleRetry();
}

void Session::ScheduleRetry() {
    if (UserDisconnected || !ReconnectEnabled || !LoggedIn || RetryCount >= 3 ||
        RetryTimer.isActive() || Socket.state() != QAbstractSocket::UnconnectedState) return;
    RetryTimer.start(1000 << RetryCount++);
}

bool Session::SendFrame(quint32 Type, const void *Payload, qsizetype Size) {
    if (!IsConnected()) return false;
    const ChatPacketHeader Header{Type, static_cast<quint32>(Size)};
    QByteArray Bytes(reinterpret_cast<const char *>(&Header), sizeof(Header));
    if (Size) Bytes.append(reinterpret_cast<const char *>(Payload), Size);
    return Socket.write(Bytes) == Bytes.size();
}

void Session::SendIdentity() {
    ClientInfo Info{};
    Info.Type = UserType;
    WriteField(Info.ClientName, Local.Name);
    WriteField(Info.Title, Local.Title);
    if (!SendFrame(static_cast<quint32>(ChatPacketType::ClientInfo), &Info, sizeof(Info))) {
        Error(QStringLiteral("Failed to send handshake."));
        Socket.abort();
    }
}

void Session::QueryOnlineUsers() {
    SendFrame(static_cast<quint32>(ChatPacketType::QueryOnlineUsers), nullptr, 0);
}

void Session::Changed() {
    ++ChangeRevision;
    if (OnChanged) OnChanged();
}

void Session::Error(const QString &Text) {
    Append(Selected, {{}, Text, QDateTime::currentDateTime(), false, true});
    if (OnError) OnError(Text);
    Changed();
}

int Session::FindOrCreate(const Identity &Peer) {
    for (int I = 0; I < Chats.size(); ++I) {
        if (Chats[I].Peer.Name == Peer.Name) {
            Chats[I].Peer.Title = Peer.Title;
            return I;
        }
    }
    // 保持历史有界；在线用户上限为 64，优先淘汰最久的离线会话。
    if (Chats.size() >= 128) {
        for (int I = 1; I < Chats.size(); ++I) {
            if (I != Selected && !Chats[I].Online) {
                Chats.removeAt(I);
                if (Selected > I) --Selected;
                break;
            }
        }
    }
    Chats.push_back({Peer});
    return static_cast<int>(Chats.size() - 1);
}

void Session::Append(int Index, Message Value) {
    Conversation &Chat = Chats[Index];
    if (!Value.Notice) {
        Chat.Preview = Value.Content.simplified();
        if (!Value.Own && (Index != Selected || !ViewActive)) ++Chat.Unread;
    }
    Chat.Messages.push_back(std::move(Value));
    ++Chat.MessageRevision;
    qsizetype Count = 0;
    for (const Conversation &Item : Chats) Count += Item.Messages.size();
    if (Count > MessageLimit) {
        int Oldest = -1;
        for (int I = 0; I < Chats.size(); ++I)
            if (!Chats[I].Messages.isEmpty() && (Oldest < 0 ||
                Chats[I].Messages.front().ReceivedAt < Chats[Oldest].Messages.front().ReceivedAt)) Oldest = I;
        if (Oldest >= 0) {
            Chats[Oldest].Messages.removeFirst();
            ++Chats[Oldest].MessageRevision;
        }
    }
}

void Session::Select(int Index) {
    if (Index < 0 || Index >= Chats.size()) return;
    Selected = Index;
    if (ViewActive) Chats[Selected].Unread = 0;
    Changed();
}

void Session::SetViewActive(bool Active) {
    ViewActive = Active;
    if (Active) Chats[Selected].Unread = 0;
    Changed();
}

void Session::SetDraft(const QString &Text) { Chats[Selected].Draft = Text; }

bool Session::SendChatMessage(const QString &Text) {
    const QString Content = Text.trimmed();
    if (Content.isEmpty()) return false;
    if (!IsConnected()) {
        Error(QStringLiteral("Chat is not connected."));
        return false;
    }
    if (Content.toUtf8().size() >= ChatContentCapacity) {
        Error(QStringLiteral("Message exceeds the 1023-byte UTF-8 limit."));
        return false;
    }
    Msg Value{};
    WriteField(Value.From, Local.Name);
    WriteField(Value.To, Chats[Selected].Peer.Name);
    WriteField(Value.Content, Content);
    if (!SendFrame(static_cast<quint32>(ChatPacketType::Message), &Value, sizeof(Value))) {
        Error(QStringLiteral("Failed to send message."));
        return false;
    }
    Chats[Selected].Draft.clear();
    return true; // 等待服务器回显，避免自己发送的消息显示两次。
}

void Session::UpdateUserTitle(const QString &Name, const QString &Title) {
    if (!IsConnected()) return;
    UserTitleUpdate Value{};
    WriteField(Value.UserName, Name);
    WriteField(Value.Title, Title);
    SendFrame(static_cast<quint32>(ChatPacketType::UpdateUserTitle), &Value, sizeof(Value));
}

void Session::ReadFrames() {
    ReceiveBuffer += Socket.readAll();
    while (ReceiveBuffer.size() >= sizeof(ChatPacketHeader)) {
        ChatPacketHeader Header{};
        std::memcpy(&Header, ReceiveBuffer.constData(), sizeof(Header));
        if (Header.Size > 1024 * 1024) {
            Error(QStringLiteral("Invalid packet size."));
            UserDisconnected = true;
            Socket.abort();
            return;
        }
        const qsizetype FrameSize = sizeof(Header) + Header.Size;
        if (ReceiveBuffer.size() < FrameSize) return;
        const QByteArray Payload = ReceiveBuffer.mid(sizeof(Header), Header.Size);
        ReceiveBuffer.remove(0, FrameSize);
        const auto Type = static_cast<ChatPacketType>(Header.Type);
        if (Type == ChatPacketType::Message && Payload.size() == sizeof(Msg)) {
            Msg Value{};
            std::memcpy(&Value, Payload.constData(), sizeof(Value));
            if (Value.FromType && Value.FromType == LastMessageId) continue;
            LastMessageId = Value.FromType;
            const Identity Sender = ParseIdentity(Field(Value.From));
            const Identity Target = ParseIdentity(Field(Value.To));
            const bool Own = Sender.Name == Local.Name;
            const int Index = Target.Name == "0" ? 0 : FindOrCreate(Own ? Target : Sender);
            Append(Index, {Sender, Field(Value.Content), QDateTime::currentDateTime(), Own, false});
        } else if (Type == ChatPacketType::OnlineUsers && Payload.size() == sizeof(EnumMsg)) {
            EnumMsg Value{};
            std::memcpy(&Value, Payload.constData(), sizeof(Value));
            for (Conversation &Chat : Chats) Chat.Online = false;
            OnlineUsers = std::clamp(Value.OnlineNumber, 0, static_cast<int>(ChatMaxOnlineUsers));
            for (int I = 0; I < OnlineUsers; ++I) {
                const Identity User = ParseIdentity(Field(Value.OnlineUsers[I]));
                if (User.Name.isEmpty() || User.Name == Local.Name) continue;
                Chats[FindOrCreate(User)].Online = true;
            }
        } else if (Type == ChatPacketType::ClientInfo && Payload.size() == sizeof(ClientInfo)) {
            ClientInfo Value{};
            std::memcpy(&Value, Payload.constData(), sizeof(Value));
            if (Field(Value.ClientName) == Local.Name && Field(Value.Title) != Local.Title) {
                Local.Title = Field(Value.Title);
                if (OnLocalTitleChanged) OnLocalTitleChanged(Local.Title);
            }
        } else if (Type == ChatPacketType::Notice) {
            Append(Selected, {{}, QString::fromUtf8(Payload), QDateTime::currentDateTime(), false, true});
        }
        Changed();
    }
}

} // 命名空间 AegisNT::Chat
