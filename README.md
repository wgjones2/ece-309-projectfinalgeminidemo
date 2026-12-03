# MiniHarness — Live Gemini API Demo (`ece-309-projectfinalgeminidemo`)

This repository extends my completed ECE 309 MiniHarness final project (`ece-309-projectfinal`) with a minimal live `GeminiModelClient` (`include/model/gemini_client.h`, `src/model/gemini_client.cpp`) so the C++ agent harness can run real interactive terminal chats and multi-step tool calls against Google's free-tier Gemini API.

All core data structures (`Conversation`, `SentinelScanner`, `ToolRegistry`, `Workspace`, `calc_evaluate`, `MinHeap`/`top_k`, `LruCache`, `MemoryIndex`, `select_context`, `PolicyChain` + policies, `DepGraph`, and `SkillIndex`) and all original unit and end-to-end tests remain intact.

## Quickstart (Linux / WSL2)

### 1. Build
Requires a C++17 compiler, CMake, and `curl` (pre-installed on Ubuntu/WSL):

```bash
cmake -S . -B build -DMH_WERROR=ON
cmake --build build -j
cd build && ctest --output-on-failure && cd ..
```

### 2. Set a Free Gemini API Key
Create a free API key in [Google AI Studio](https://aistudio.google.com/apikey) (no credit card required), then either export it or place it in a `.env` file (ignored by git):

```bash
export GEMINI_API_KEY="your_api_key_here"
# OR save it in .env:
echo 'GEMINI_API_KEY=your_api_key_here' > .env
```

### 3. Chat & Use Tools Live in the Terminal

```bash
# Default Flash-Lite model (gemini-2.5-flash-lite, with automatic fallback on 503/429) with all 12 tools
./build/miniharness --gemini

# Persist long-term memories and command audit logs across sessions, with a context token budget
./build/miniharness --gemini --memory memories.txt --audit audit.log --context-budget 4000

# Choose a specific Gemini model or save the session transcript for --replay
./build/miniharness --gemini --model gemini-2.5-flash --save session.transcript
```

Example prompts to try at `you> `:
- *"List the files in the workspace and summarize `notes/todo.txt`."* (`list_dir`, `read_file`)
- *"Calculate `(48 * 19) / 3 + 12.5` with the calculator tool."* (`calculator`)
- *"Remember that my ECE 309 demo is on Thursday at 3 PM, then list all memories."* (`remember`, `list_memories`)
- *"Search available skills for CSV reporting and load `csv-report`."* (`list_skills`, `load_skill`)
- *"Run `git status` using `run_command`."* (triggers `PolicyChain` + terminal `[confirm] Run 'git status'? (y/n)` prompt)
- Type *"quit"* (or press `Ctrl+D`) to end the session.

---

## Original Final Project Overview

This final project for ECE 309 builds upon my previous code for Projects 2 and 3. It implements `MinHeap`, `top_k`, `LruCache`, `MemoryIndex` (BST), and `select_context` for memory and context budgeting; the four command policies and composite `PolicyChain` for simulated command permission checks; and `DepGraph` (DFS and BFS) plus `SkillIndex` (inverted index) for skills.
