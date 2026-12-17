# <p align="center"> Nix-AI</p>

<p align="center"> >>> A freestanding AI agentic workspace. <<< </p>

<p align="center">
  <img src="screenshot_20261203_224049.png" alt="SharkOS pixel-art shark promo animation" width="720">
</p>

<p align="center">
  <a href="https://github.com/mayshecry/nix-ai">Source code</a> ·
  <a href="https://github.com/mayshecry/nix-ai/releases">Releases</a>
</p>


**A terminal coding assistant by @mayshecry for Linux and Windows (MSYS2).** Chat with a local Ollama model or a hosted API, inspect what the model wants to do, and approve individual actions in your workspace. Nix-AI keeps the conversation in memory; it does not write a chat transcript.

## Build and run

Extract the source bundle, then run `./nix-ai`. The launcher reuses `nix-ai.bin` if runnable. Otherwise it checks for GCC, Make, pkg-config and the curl, json-c, OpenSSL and libxml2 development packages. On apt-get, dnf or pacman systems it shows the package list and asks before invoking the package manager (using sudo when necessary). It builds the client as the current user, then starts it in your original working directory. No Ollama installation, model download, or cloud account is created by the launcher. On other distributions install the prerequisites manually. After editing source, run `make` to rebuild. `sudo make install` after building installs a `nix-ai` command under `/usr/local/bin`.

**Choose a backend:**

- **Local:** Install Ollama and pull a model, for example `ollama pull llama2-uncensored:7b` (the default). Type `/model` to select another installed tag. Nix-AI calls Ollama’s HTTP API; it does not embed llama.cpp or vLLM.
- **Cloud:** No Ollama installation or launch flag is required. In the terminal UI, type `/key oneprovider` (or `openai`, `anthropic`, or `deepseek`), create or unlock the vault, and paste the key **at the hidden prompt**. In the browser UI, use **Settings** to unlock/create the vault, enter a key, and select a provider/model. Switching to a different provider starts a fresh chat; earlier messages are not uploaded to it.

## Browser UI

Run `./nix-ai --webserver` to start the browser interface instead of the terminal UI. It serves the Nix-AI dark/teal interface on port `8765` and prints the loopback and private LAN URLs to use; choose another port with `--web-port PORT`. The page supports chat, provider/model selection, workspace selection, encrypted-vault unlock/create and key storage, streaming local replies, and one-time approval prompts for local actions.

The listener binds only to loopback and detected **private LAN addresses** (RFC 1918/shared/link-local IPv4 or IPv6 ULA); it does not bind to public interface addresses or wildcard `0.0.0.0`. It also rejects connections whose source address is not loopback or a private/link-local range. Nix-AI prints the reachable URLs and a random per-run access code; enter that code in the browser before using the UI. If no private LAN address is available, only loopback is served. The transport is plain HTTP, so use this only on a trusted LAN or use the SSH tunnel below on untrusted networks. Don’t configure router port-forwarding; some routers rewrite forwarded source addresses, which can defeat source-address filtering.

For an explicit **Cloudflare Tunnel** (which makes the app reachable through your Cloudflare hostname), opt into trusted loopback-proxy headers:

```sh
./nix-ai --webserver --web-proxy
cloudflared tunnel --url http://127.0.0.1:8765
```

Open the `trycloudflare.com` URL printed by `cloudflared`, then enter Nix-AI’s access code. `--web-proxy` accepts the tunnel’s public Host/HTTPS Origin only from a loopback or private-LAN connection; it does not open a public listener. A Cloudflare Tunnel is still public ingress by design, so configure **Cloudflare Access** (or an equivalent identity policy) and keep the Nix-AI access code private. Do not use `--web-proxy` with an untrusted local proxy.

To use the browser from your laptop while Nix-AI runs remotely without publishing a tunnel, forward the port over SSH from a second local terminal:

```sh
ssh -L 8765:127.0.0.1:8765 user@host
```

Then open `http://127.0.0.1:8765` on your laptop. Stop the server with Ctrl+C in the SSH terminal. Chat remains in RAM and is cleared at shutdown.

## SSH terminals

Nix-AI’s interactive interface works over an SSH pseudo-terminal (PTY), including remote resize and key input. Start a normal interactive SSH shell, or force PTY allocation when running it as a remote command:

```sh
ssh -t user@host 'cd /path/to/project && ./nix-ai'
```

If your SSH client or server does not allocate a PTY automatically, use `ssh -tt`. Do not pipe or redirect the interactive session; it needs a terminal on both stdin and stdout. The program restores the remote terminal settings on normal exit and handles disconnect/termination cleanup through its supervisor. Run the Ollama endpoint on the remote host or configure the remote session to reach an allowed loopback endpoint; the default local endpoint is `127.0.0.1:11434`.

## Windows (MSYS2)

The Windows port currently targets the **MSYS2 MSYS shell/runtime** (POSIX compatibility layer), not a standalone native-MinGW executable. Install MSYS2, open the **MSYS** terminal (not UCRT64/MinGW), install the toolchain and libraries, then build from the repository:

```sh
pacman -S --needed base-devel gcc make pkgconf libcurl-devel json-c-devel openssl-devel libxml2-devel git
make windows-msys2
./nix-ai.exe
```

Run Nix-AI inside that MSYS terminal so its POSIX terminal/process environment is present. It can reuse a reachable local Ollama API on the configured port or start `ollama serve` from `PATH`; cloud providers and the encrypted passphrase vault work as on Linux. Windows currently does **not** provide the systemd service detector or TPM-backed device auto-unlock (`/device enable` reports unsupported). The MSYS2 application binary depends on the MSYS2 runtime and libraries and is not yet a self-contained `.exe` suitable for a clean Windows machine.

## Your first approved action

1. Start Nix-AI from your project directory. That directory is already the workspace; no picker or setup is required. To switch projects, type `/files`. Highlight a directory, press Enter to open it, then **s** to select the directory shown at the top. Alternatively, type `/workspace /path/to/project`.
2. Ask: **“Create `hello.c` in this workspace. Make it print Hello, world.”**
3. Review the destination and contents. For a long proposal, click **Next page** or press Space. On the final page, click **Accept once** or type `ALLOW` and press Enter. Choose **Deny** or press Esc to leave the workspace unchanged.
4. Read the **Local receipt** for the actual result. After success, the model can continue the task, but each new action needs another approval.

| Action | What the client permits |
| --- | --- |
| Map the workspace | `MAP .` or `MAP src` proposes a sorted relative-path snapshot, not file contents. Review before sharing. The walk is bounded to four levels and 128 entries, skips hidden and common generated directories, and never follows symlinks. |
| Read a text file | `READ src/main.c` requests a snapshot. Review the actual text and destination model before approving. Binary data and linked files are refused. For files larger than 32 KiB use `READ path#L1-L80` for a bounded excerpt (500 lines and 32 KiB maximum; scanning limited to 8 MiB). |
| Create a directory | One directory under the selected workspace, mode `0700`. Missing parents need separate approvals. |
| Create a file | One **new** file, mode `0600`. The reviewed contents are published without overwriting an existing file. |
| Run a command | Any installed executable on the absolute directories of your `PATH`, or an explicit executable path, with quoted arguments. Every invocation has a fresh approval screen showing its executable, arguments and working directory. Esc cancels; the foreground runner times out after two minutes. Output is shown locally; the model receives the receipt, not the output. |

The built-in file creation tool does not edit or delete existing files. **Approved commands are not sandboxed:** they run as your OS user and can modify or delete files outside the workspace, access the network, or start subprocesses. Review scripts, interpreters and build targets before approving: one approval covers the behavior of that program, not each child it starts. There is no always-allow mode. Commands are non-interactive, use no shell expansion, and receive only `PATH` and `LC_ALL`. Standalone shell built-ins, pipelines and redirects are not interpreted by `/run`. Paths may be relative or absolute **inside** the workspace. Hidden components, `..`, and symlinked parent directories are rejected. File creation uses a private temporary file in the selected workspace and publishes it without overwriting an existing file. Approval is permission to write, not a guarantee that generated code is safe to run.

Generated code defaults to no comments or Python docstrings unless you request them. This is a model instruction, not a filter that strips strings from source files.

## Chat formatting

Assistant replies render Markdown headings (`#` through `######`), bold and italic spans, inline code, and bullet lists. Backtick and tilde fences display syntax-highlighted code with a language label when supplied. Code keeps its indentation and literal Markdown characters, including while a reply streams. Formatting changes the display only: user input, file attachments, and action reviews are not interpreted as Markdown.

### Response statistics

Each model request has an elapsed timer. Completed replies show total request time and, when reported, output tokens. Ollama generation speed uses `eval_count / eval_duration` (duration converted from nanoseconds); first-text latency excludes thinking-only chunks. Hosted speed uses reported output tokens divided by the entire request time and is labeled **overall**. Unavailable measurements are omitted, not guessed. Stats stay in the terminal session, not in prompts or a log.

## Web search

**Public professional research:** `Who is NAME?` and `Who was NAME?` automatically offer one review listing three searches across Tavily and Parallel for public profiles, official sites, employers, publications, talks and interviews. Up to two new result pages per query are read; duplicate URLs are skipped. A matching indexed snippet is not a verified page, and this is not an exhaustive background check. Both providers receive their disclosed queries even when the first search succeeds. `--debug-web` uses the same plan for these questions.


No search key is required. Ask **“Who was Ada Lovelace?”** or **“Look up the latest Python release”**. These requests and `/search` first send just the lookup request to the selected model (including a hosted provider if selected) to draft a focused search term. You review the generated query before any search engine receives it. The default backend is Tavily's keyless Search API; if it cannot provide usable results, the same approved query goes to Parallel's keyless MCP web_search. No API key required. Both providers may impose limits.

Nix-AI displays the exact query and destination providers before contacting search providers. One approval covers that lookup, up to three distinct public result URLs and up to four public redirects per result. The TUI shows **Searching the web...** rather than raw snippets or page text; the model receives the evidence and writes the visible answer. For a natural “Who is/was” lookup, a matching title alone is not evidence: the readable page body must also contain the requested name. Confirmed pages contribute a bounded passage around the name. If a page cannot be confirmed, matching indexed titles, public profile links and snippets remain available as explicitly unconfirmed evidence; the assistant is instructed not to infer a biography or home city from a URL. Other lookups may answer from snippets if the pages cannot be read. A later lookup requires fresh approval. The immediate model answer cannot launch an agent action. Use `/search QUERY` to explicitly request the same keyless search, or ask the model to propose a search. For the legacy Brave snippet backend, explicitly set `NIX_SEARCH_PROVIDER=brave` and `BRAVE_SEARCH_API_KEY` for `/search` and model-proposed searches. Natural quick-lookup prefixes always use the keyless path. Queries go to the disclosed services; results and any approved page text enter the selected model's conversation.

## Reading full pages

Use `/browse https://example.org/article` to fetch an actual public HTML page, without a search API key. The review shows the exact URL and the receiving model. Approval includes up to four public redirects for that page. The built-in curl library prefers HTTPS and can retry HTTP if the initial HTTPS connection cannot be established. It does not bypass certificate failures. HTTP is unencrypted. Only readable HTML text and the source URL enter page evidence, not markup, scripts, styles or link destinations. The model can also propose `BROWSE URL` in a normal chat turn.

The reader extracts text, code and HTTP(S) links from static markup, not just snippets. It does not execute JavaScript, submit forms, fetch subresources, send browser cookies, or use an authenticated browser profile. It connects directly to public IPv4 addresses on standard web ports. Limits: 20 seconds per approved request, 2 MiB downloaded after decompression, and 128 KiB extracted. Oversize pages are rejected rather than silently truncated. Page text stays in chat memory and is shared with the selected backend; it is untrusted evidence, not permission for another action. For web content requiring JavaScript, login, PDF rendering, or IPv6-only access, use a conventional browser.

Use **Page Up / Page Down** at the chat prompt to scroll through the transcript. **Ctrl+E** returns to the latest reply. Sending a new prompt also returns to the bottom.

## Terminal reference

| Command or key | Effect |
| --- | --- |
| `/model` | Search local and hosted catalogs. Type to filter, use arrows to move, Enter to select, Esc to cancel. |
| `/provider PROVIDER MODEL_ID` | Select a known hosted model ID directly. `/provider ollama` returns to local chat. |
| `/map` · `/map src` | Review and optionally attach a fresh project map, without reading file contents. |
| `run git status` · `please run nmap --version` | Literal command shortcuts: the client checks for the executable without running it, then shows its path and arguments for one-time approval. Missing commands are not installed. Use the exact arguments you want. |
| `/run ls -l src` | Request an executable and arguments in the active workspace; e.g. `/run git status` or `/run make test`. Output stays local. |
| `src/gui.c` or `./src/gui.c` | A relative path entered on its own opens the same file-attachment review as `/read`. Paths resolve from the selected workspace, not the executable directory. |
| `/read PATH` | Attach one reviewed workspace file to the current chat. Then ask a question about it. Unlike a local browser preview, approved file contents are sent to the selected backend on subsequent requests. |
| `/files` or `/workspace` | Browse locally. Enter opens a folder or previews a file; Backspace goes up; `.` toggles hidden entries; Esc cancels. |
| `/workspace PATH` | Use an existing directory directly. Selecting a workspace clears the previous conversation. |
| `/key PROVIDER` | Add or replace a credential in the encrypted vault. Do not put the key on the command line. |
| `/unlock` · `/lock` | Unlock saved keys or forget unlocked vault credentials in this session. |
| `/device enable` · `/device disable` | Enroll or remove hardware-backed auto-unlock for the unlocked vault. |
| Ctrl+L · Ctrl+U | Clear chat and prompt history, or clear only the input line. |
| Esc · Ctrl+C | Cancel generation, or quit from the prompt. |

## Models and servers

**Ollama.** By default Nix-AI checks system and user systemd managers for an active `ollama.service` and probes the local API. If available, it reuses the endpoint without changing the service. Otherwise it tries to start a dedicated loopback server. Use `--private-server` to require a dedicated server, `--external-server` for an existing loopback endpoint, or `--cloud` to skip local server startup. `--model TAG` sets the starting Ollama model. Run `./nix-ai --help` for connection options.

**Hosted APIs.** Direct OpenAI, Anthropic, and DeepSeek connections use their respective credentials. OneProvider uses `https://api.oneprovider.dev/v1/models` for discovery and `/v1/chat/completions` for chat. GPT, Claude, DeepSeek, Gemini, and Grok IDs appear when returned by the catalog; access and chat compatibility depend on your account. Opening `/model` queries configured providers for model metadata, not with your conversation. Hosted replies arrive as complete messages; Ollama replies stream.

## Privacy and credentials

- **Chat:** No client transcript, history file, or command-output log. Chat stays in RAM until cleared or the session ends. There is **no periodic reset by default**; `--wipe SECONDS` opts in. Approved files remain on disk.
- **Backends:** The selected backend receives the conversation and action receipts. A dedicated Ollama server discards stdout and stderr. An existing system service keeps its own journal policy. Cloud providers may retain requests and charge for usage. Nix-AI does not erase provider records, shared system journals, terminal recordings, or backups.
- **Saved keys:** `~/.nix-ai/keys.enc` is owner-only (`0600`, directory `0700`). Keys are encrypted with AES-256-GCM using a fresh nonce per save. A random salt and scrypt (`N=32768`, `r=8`, `p=1`) derive the encryption key from your passphrase. The passphrase is not saved. Environment keys are also supported: `OPENAI_API_KEY`, `ANTHROPIC_API_KEY`, `DEEPSEEK_API_KEY`, and `ONEPROVIDER_API_KEY`. They are not automatically persisted and remain available after `/lock`.
- **Device unlock:** After `/unlock`, run `/device enable`. This requires a compatible `systemd-creds` with user-scoped credentials, a working credential service, and TPM 2.0. Enrollment verifies a host-and-TPM-bound credential before installing `~/.nix-ai/device.cred`; it rejects host-only protection. Keep your passphrase for recovery after a hardware or boot-policy change. `/device disable` removes local enrollment, not backup copies. Encryption at rest does not protect an unlocked account from other processes controlling it.

## Development

| Source | Responsibility |
| --- | --- |
| `main.c`, `session.c`, `memory.c`, `app.h` | Session supervision, input handling, buffers, and shared interfaces |
| `ui.c`, `files.c`, `models.c` | Terminal rendering, workspace browser, and model picker |
| `agent.c` | Proposal validation, approval, execution, and receipts |
| `ollama.c`, `private.c`, `service.c`, `cloud.c` | Local and hosted inference, service discovery, and private server lifecycle |
| `vault.c`, `device.c` | Encrypted key storage and optional TPM enrollment |

All C sources and headers are under `src/`. The repository includes a `.clang-format` style; the formatting pass used clang-format 18.1.8.

```sh
make format         # Apply the style to src/*.c and src/*.h
make format-check   # Check formatting without modifying files
make test           # Build and run the Python 3 integration suite
```

The tests use pseudo-terminals and mock APIs to exercise approvals, workspace confinement, server selection, model switching, cloud request formats, and credential handling. No model download or paid API key is needed. Mock tests do not verify live provider availability or successful enrollment on a physical TPM.

### Inspect a raw local response

`./nix-ai --debug-raw gpt-oss-uncensored-8gb:latest` asks for a hidden prompt and streams the unmodified `/api/chat` response body to stdout. Requires Python 3 and an already-running local Ollama (127.0.0.1, `OLLAMA_PORT` or 11434). This baseline sends only your prompt: no Nix system prompt, tools, search, history or retry. Status/errors use stderr; nothing is saved by the command. Output stays visible in terminal scrollback. Pipe a multiline prompt on stdin if needed.

For constrained GPUs, prefix `./nix-ai` or `./nix-ai --debug-web MODEL` with `NIX_LOW_VRAM=1`. Local model requests, including retries, then use a 2048-token context and batch size 64. Web evidence excerpts are shortened. Cloud and the bare `--debug-raw` baseline are unchanged.
