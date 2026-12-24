#pragma once

#include <QLocalServer>

#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/// Makes the server look restarted: clients are told which process was the last to call
/// listen(), and that is a new one now. The server goes on answering as before.
inline void listenFromAnotherProcess(const QLocalServer &server)
{
    const int socket = static_cast<int>(server.socketDescriptor());
    const pid_t child = fork();
    if (child == 0) {
        listen(socket, 50);
        _exit(0);
    }
    waitpid(child, nullptr, 0);
}
