# Unix Shell

A small Unix command interpreter written in C. Run it at a terminal or pass it a command file to exercise process creation, foreground and background execution, and signal handling.

## Build and run

Use Linux with GCC and GNU Make.

```sh
make
./my_shell
```

The shell splits input on spaces and tabs. Operators must be separate tokens. Use the following commands at the `myshell$` prompt:

| Command | Behavior |
| --- | --- |
| `echo hello` | Launch a foreground child and wait for it. |
| `cd /tmp` | Change the shell's working directory. Exactly one argument is required. |
| `sleep 5 &` | Start a background child and return to the prompt. |
| `false && echo still-runs` | Run both commands serially. A nonzero exit status does not short-circuit the sequence. |
| `echo left &&& echo right` | Start both foreground commands before waiting. Their output order can vary. |
| `exit` | Send SIGTERM to tracked background children and wait for them before exiting. |

For batch mode, create a text file and pass its path:

```sh
printf '%s\n' 'pwd' 'cd /tmp' 'pwd' 'false && echo next' 'exit' > commands.txt
./my_shell commands.txt
```

Use a single operator style per line. The parser handles whitespace-delimited tokens and simple separators. Quoting, expansion, pipes, and redirects are outside its grammar.

## Process and signal handling

The shell uses `fork()`, `execvp()`, and `waitpid()`. It runs `cd` in the parent so the directory change persists. Before each input cycle, it reaps exited children with `WNOHANG` and clears their entries in the background PID table.

Foreground children restore default SIGINT handling and remain in the shell's process group. At a terminal, Ctrl+C interrupts them while the parent records the signal in a `volatile sig_atomic_t` flag. That flag stops the remainder of a serial sequence. For parallel execution, the shell saves the child PIDs and waits after launching the group. Each background child calls `setpgid(0, 0)` to separate itself from terminal SIGINT delivery to the foreground group.

## Validation and scope

Built on Debian Linux with GCC 14. Batch checks exercised directory changes, serial execution after a nonzero exit, parallel execution, and invalid `exit` arguments. A pseudo-terminal check exercised Ctrl+C at the prompt and during serial and parallel commands, plus background isolation, reaping, and exit. GCC reports a signed/unsigned comparison warning in the supplied tokenizer.

The shell tracks direct children and has a fixed-size PID table. Its explicit `exit` command performs background cleanup. End-of-file reaches a separate exit path. This is a teaching shell with a small input grammar and fixed token buffers. Use short, trusted commands.

## Coursework and attribution

Completed at William & Mary from a course-provided C shell starter. The project added execution modes, built-ins, background cleanup, and signal handling. AI-assisted development contributed suggestions and code for several stages. The student revised parsing and signal behavior and checked the resulting implementation.
