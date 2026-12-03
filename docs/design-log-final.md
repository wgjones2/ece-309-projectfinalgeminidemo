# Final Project Design Log

**Author:** Walter Jones · **P2 code used:** my own conversation.h, conversation.cpp, sentinel_scanner.h, sentinel_scanner.cpp · **P3 code used:** my own tool_registry.h, tool_registry.cpp, workspace.cpp, calculator_eval.cpp
**Tools used:** Claude to review my pseudocode structure before I started writing code; VS Code autocomplete while writing code; Gemini for final debugging and review; WSL/GCC with ASan and UBSan for compilation and testing.

## 1. LRU cache: why get and put are O(1)

The LRU cache approach combines a std::unordered_map with my own doubly linked list. The head is the most recently used while the tail is the least.

With the get() call on a middle node X (between nodes P and N, with head H), the map_.find(key) operation finds node X. Then, the unlink(X) operation unlinks node X with 4 pointer writes (P->next = N, N->prev = P, X->prev = nullptr, X->next = nullptr). After that, the push_front(X) operation moves X to the head with another 4 pointer writes (X->prev = nullptr, X->next = H, H->prev = X, head_ = X). Total 8 constant operations.

Next, take a put() call when the cache is full and its capacity is at least 2, where victim is the tail_ and P is the node before it. With unlinking of the victim, the victim becomes disconnected with 4 pointer writes (P->next = nullptr, tail_ = P, victim->prev = nullptr, victim->next = nullptr). After that, the map_.erase(victim->key) and delete victim operations happen. The push_front(M) operation adds the new node M at the head with 4 pointer writes (M->prev = nullptr, M->next = head_, head_->prev = M, head_ = M). Finally, the map_[key] = M operation occurs. This is also a constant number of operations. The list always updates only a fixed number of pointers without ever scanning the list, and the hash map lookups are O(1) on average, so both operations take constant time.

## 2. Heap and top_k

top_k is O(n * log(k)) because it keeps a MinHeap of at most k items holding the k largest values seen so far, with the smallest of those k on top. For each of the n input items, it pushes if size() < k, or compares against heap.top() and pops and pushes only when the new item is larger. Because the heap only holds k items at most, its height is at most about log_2(k). That means that each pop or push takes O(log(k)), therefore across n items it's O(n * log(k)).

In heap_top_k_matches_sort_and_timing (100,000 random ints, k = 10), top_k took 9.66 ms while std::sort took 77.00 ms, about 8 times faster.

## 3. BST height

In bst_in_order_and_hand_drawn_height, inserting ids 1 to 1000 gave a height of 1000 in sequential order and 23 in shuffled order.

When the IDs arrive in increasing order, every insert goes all the way down the right side and the tree becomes a straight line with length n. Because find() walks one path from the root, its worst case goes from O(log(n)) when balanced to O(n). A self-balancing tree like an AVL tree, which tracks subtree heights and rotates whenever left and right heights differ by more than 1, keeps the height O(log n).

## 4. Three colors in DFS
     
DepGraph::order_from() marks nodes white, gray, or black corresponding to unvisited, currently on the active search path, or finished. Gray and black have to be different because reaching a gray node means the search looped back to an unfinished ancestor. You have to properly mark nodes as finished so reaching them again is not mistaken for a loop. Take the diamond a -> b, a -> c, b -> d, c -> d, which has no cycle. With only visited/not visited, d would already be marked visited from the first discovery through b, so when c reaches d a two-color version would report a cycle that isn't there. Three colors avoid this because d is black, not gray.

## 5. Inverted index vs. linear scan

Average time per query over 20 two-word queries on 10-word documents from a 120-word vocabulary in index_postings_once_and_timing:

| documents | index (ms/query) | linear (ms/query) |
| --------- | ---------------- | ----------------- |
| 100       | 0.056            | 3.310             |
| 1,000     | 0.220            | 32.676            |
| 5,000     | 0.956            | 165.426           |

linear_search re-reads and tokenizes every document on every query, so its time grows linearly. The inverted index only checks the posting lists of the query words, staying under 1 ms per query and running about 173 times faster at 5,000 documents.

## 6. Threat model
     
The default policy chain blocks common shell chaining and redirection patterns and limits commands to a whitelist rather than trusting a comprehensive blacklist. It asks for confirmation before running git, make, g++, or python3, and it caps commands at 5 per 60 seconds. However, it doesn't sandbox commands to a virtual environment nor does it inspect approved programs for malicious intent. For example, an approved (but not inspected) python3 program can maliciously run code to delete files, read data outside the workspace, open network connections, etc. It is a start but a virtual approach that is truly sandboxed would be a better approach.

## 7. What I would design differently

I made the choice for DepGraph to only store the forward requires_ edges, so every dependents() call has to rebuild the whole reversed graph first. This keeps add_edge() very simple since it updates only one map, but it costs an extra O(V+E) per call. If this was a real product I would keep a required_by_ map updated inside add_edge() since it would let dependents() start the breadth-first search immediately.
