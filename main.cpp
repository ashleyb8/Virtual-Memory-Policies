#include <iostream>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/errno.h>
#include <linux/ptrace.h>
#include <sys/user.h>
#include <getopt.h>

int main(int argc, char* argv[]) {
    const char *policy = "fifo";
    bool verbose = false;
    int opt;
    while ((opt = getopt(argc, argv, "+p:v")) != -1) {
        if (opt == 'p') {
            policy = optarg;
        } else if (opt == 'v') {
            verbose = true;
        }
    }
    if (optind >= argc) {
        std::printf("Usage: %s [-p fifo|lru|clock|lfu] [-v] command [args...]\n", argv[0]);
        return 1;
    }
    }

    long page_size = sysconf(_SC_PAGESIZE);
    pid_t ch_pid = fork();
    if (ch_pid == 0) {
        // Tell parent to trace this process
        ptrace(static_cast<__ptrace_request>(PTRACE_TRACEME), getpid(), nullptr, nullptr);
        raise(SIGSTOP); // stop myself so the parent can start tracing
        execvp(argv[optind], &argv[optind]);
    } else {
        user_regs_struct regs;
        // Wait for the child to stop before starting to trace its instructions
        wait(nullptr);
        perror("After first wait in parent");
        ptrace((__ptrace_request) PTRACE_SETOPTIONS, ch_pid, nullptr, PTRACE_O_TRACESYSGOOD);
        perror("After PTRACE_SETOPTIONS");
        // Start tracing at the (first) instruction of the child process
        ptrace((__ptrace_request) PTRACE_SINGLESTEP, ch_pid, nullptr, nullptr);
        perror("After PTRACE_SINGLESTEP");
        while(true) {
            errno = 0;
            pid_t who = wait(nullptr);
            if (errno)
                perror("After parent wait in loop");
            if (who == -1 || errno) break;
            // Get the CPU registers; rip = address of the next instruction to be executed
            ptrace((__ptrace_request) PTRACE_GETREGS, ch_pid, nullptr, &regs);
            if (errno)
                perror("After GETREGS");
            unsigned long long page_num = regs.rip / page_size;
            if (verbose)
                std::printf("rip = 0x%llx page = 0x%llx\n", regs.rip, page_num);

            // Continue tracing to the next instruction of the child process
            ptrace((__ptrace_request) PTRACE_SINGLESTEP, ch_pid, nullptr, nullptr);
        }
        std::cout << "From Parent (policy: " << policy << ")" << std::endl;
    }
    return 0;
}
