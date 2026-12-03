#include <iostream>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/errno.h>
#include <linux/ptrace.h>
#include <sys/user.h>
#include <getopt.h>
#include <vector>
#include <cstring>
#include <cstdlib>

struct Frame {
    unsigned long long page;       // virtual page held in this frame
    unsigned long long loaded;     // reference number when loaded (FIFO)
    unsigned long long last_used;  // reference number of latest use (LRU)
    unsigned long long count;      // number of uses (LFU)
    bool ref;                      // reference bit (Clock)
};
std::vector<Frame> frames;
size_t clock_hand = 0;

size_t fifo() {
    size_t v = 0;
    for (size_t i = 1; i < frames.size(); i++)
        if (frames[i].loaded < frames[v].loaded) v = i;
    return v;
}

size_t lru() {
    size_t v = 0;
    for (size_t i = 1; i < frames.size(); i++)
        if (frames[i].last_used < frames[v].last_used) v = i;
    return v;
}

size_t clock_policy() {
    while (frames[clock_hand].ref) {
        frames[clock_hand].ref = false;
        clock_hand = (clock_hand + 1) % frames.size();
    }
    size_t v = clock_hand;
    clock_hand = (clock_hand + 1) % frames.size();
    return v;
}

size_t lfu() {
    size_t v = 0;
    for (size_t i = 1; i < frames.size(); i++)
        if (frames[i].count < frames[v].count ||
            (frames[i].count == frames[v].count && frames[i].loaded < frames[v].loaded))
            v = i;
    return v;
}

bool reference(unsigned long long page, unsigned long long now, const char *policy, size_t max_pages) {
    for (size_t i = 0; i < frames.size(); i++) {
        if (frames[i].page == page) {      // page is in memory: hit
            frames[i].last_used = now;
            frames[i].count++;
            frames[i].ref = true;
            return false;
        }
    }
    Frame f = {page, now, now, 1, true};   // page fault
    if (frames.size() < max_pages) {
        frames.push_back(f);
    } else if (!strcmp(policy, "fifo")) {
        frames[fifo()] = f;
    } else if (!strcmp(policy, "lru")) {
        frames[lru()] = f;
    } else if (!strcmp(policy, "clock")) {
        frames[clock_policy()] = f;
    } else {
        frames[lfu()] = f;
    }
    return true;
}

int main(int argc, char* argv[]) {
    const char *policy = "fifo";
    size_t max_pages = 10;
    bool verbose = false;
    bool quiet = false;
    int opt;
    while ((opt = getopt(argc, argv, "+p:n:vq")) != -1) {
        if (opt == 'p') policy = optarg;
        else if (opt == 'n') max_pages = atoi(optarg);
        else if (opt == 'v') verbose = true;
        else if (opt == 'q') quiet = true;
    }
    if (optind >= argc) {
        std::printf("Usage: %s [-p fifo|lru|clock|lfu] [-n num_pages] [-v] [-q] command [args...]\n", argv[0]);
        return 1;
    }

    long page_size = sysconf(_SC_PAGESIZE);
    unsigned long long mref = 0; // memory reference counter
    unsigned long long pf = 0;   // page fault counter
    unsigned long long last_page = 0; // last page number
    pid_t ch_pid = fork();
    if (ch_pid == 0) {
        // Tell parent to trace this process
        ptrace(static_cast<__ptrace_request>(PTRACE_TRACEME), getpid(), nullptr, nullptr);
        raise(SIGSTOP); // stop myself so the parent can start tracing
        execvp(argv[optind], &argv[optind]);
    } else {
        user_regs_struct regs;
        int status;
        // Wait for the child to stop before starting to trace its instructions
        wait(nullptr);
        // Start tracing at the (first) instruction of the child process
        ptrace((__ptrace_request) PTRACE_SINGLESTEP, ch_pid, nullptr, nullptr);
        while(true) {
            errno = 0;
            pid_t who = wait(&status);
            if (errno)
                perror("After parent wait in loop");
            if (who == -1 || errno || WIFEXITED(status)) break;
            // Get the CPU registers; rip = address of the next instruction to be executed
            ptrace((__ptrace_request) PTRACE_GETREGS, ch_pid, nullptr, &regs);
            if (errno)
                perror("After GETREGS");
            unsigned long long page_num = regs.rip / page_size;
            mref++;
            if (reference(page_num, mref, policy, max_pages))
                pf++;
            bool new_page = (page_num != last_page);
            last_page = page_num;
            if (!quiet && (verbose || new_page)) {
                std::printf("[%llu/%llu] At: %llx", mref, pf, regs.rip);
                if (new_page)
                    std::printf("  Page: %llx", page_num);
                std::printf("\n");
            }

            // Continue tracing to the next instruction of the child process
            ptrace((__ptrace_request) PTRACE_SINGLESTEP, ch_pid, nullptr, nullptr);
        }
            std::printf("Page Allocation: %zu, RefCount: %llu, Page Faults: %llu (%.4f%%)\n", max_pages, mref, pf, mref ? 100.0 * pf / mref : 0.0);
    }
    return 0;
}

