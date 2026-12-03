// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

//timing tests need #include <algorithm>, <chrono>, <iostream> and <random> added at the top
//(std::sort is fine in tests but forbidden inside the data structure files)

//heap_empty_throws_and_top_k_edges - spec §8 item 1: empty heap and top_k edge cases
TEST(heap_empty_throws_and_top_k_edges) {
    //make an empty MinHeap<int>
    MinHeap<int> h;
    // and check that top() and pop() throw std::out_of_range
    CHECK_THROWS(h.top(), std::out_of_range); //top() on an empty heap throws
    CHECK_THROWS(h.pop(), std::out_of_range); //pop() on an empty heap throws

    std::vector<int> data = {5, 1, 9, 3, 7}; //the spec example input
    CHECK_EQ(top_k(data, 0), (std::vector<int>{})); //k = 0 should be empty
    CHECK_EQ(top_k(data, 10), (std::vector<int>{9, 7, 5, 3, 1})); //k bigger than n gives every item, largest first
    CHECK_EQ(top_k(data, 2), (std::vector<int>{9, 7})); //the spec example
}

//heap_top_k_matches_sort_and_timing - spec §8 item 1: agrees with a full sort, and print both times
TEST(heap_top_k_matches_sort_and_timing) {

    std::mt19937 rng(621); // fixed seed for repeatability
    std::vector<int> data(100000); // allocate space for 100,000 random ints
	for (std::size_t i = 0; i < data.size(); ++i) { //for each element, assign a random int
		data[i] = rng();
	}
    //time top_k(data, 10) with std::chrono::steady_clock
    auto start = std::chrono::steady_clock::now(); //start timing top_k
    auto topk_result = top_k(data, 10);// call top_k with k=10
    auto end = std::chrono::steady_clock::now(); //end timing top_k
    double topk_time = std::chrono::duration<double, std::milli>(end - start).count(); //top_k time in milliseconds

    //time std::sort on a copy of the data
    auto data_copy = data; // make a copy of the data to sort
    start = std::chrono::steady_clock::now(); //start timing sort
    std::sort(data_copy.begin(), data_copy.end(), std::greater<int>()); //sort largest first
    std::vector<int> sorted_top10(data_copy.begin(), data_copy.begin() + 10); //keep the first 10
    end = std::chrono::steady_clock::now(); //end timing sort
    double sort_time = std::chrono::duration<double, std::milli>(end - start).count(); //sort time in milliseconds

    //check that the top_k result matches the sorted top 10
    CHECK_EQ(topk_result, sorted_top10);
    //print both times in milliseconds with std::cout (these numbers go in the design log)
    std::cout << "top_k time: " << topk_time << " ms\n"; //print the top_k time
    std::cout << "sort time: " << sort_time << " ms\n"; //print the sort time
}

//lru_get_refreshes_and_put_updates - spec §8 item 2: recency, update in place, and stats
TEST(lru_get_refreshes_and_put_updates) {
    LruCache<std::string, std::string> cache(3); //make a cache of capacity 3
    cache.put("a", "value_a"); //fill the cache to capacity
    cache.put("b", "value_b");
    cache.put("c", "value_c"); //list is now c b a

    const std::string* value_a = cache.get("a"); //get "a" to make it most recent
    CHECK_EQ(value_a != nullptr, true); //check that "a" was found
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"a", "c", "b"})); //check MRU order after access

    cache.put("b", "21"); //update the value of "b" to 21
    CHECK_EQ(cache.stats().evictions, std::size_t{0}); //updating an existing key does not evict
	CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"b", "a", "c"})); //"b" moved to the front
	const std::string* hit_b = cache.get("b"); //verify the updated value was stored
	REQUIRE(hit_b != nullptr); //"b" must still be cached
	CHECK_EQ(*hit_b, std::string("21")); //the value was replaced
    CHECK_EQ(cache.stats().evictions, std::size_t{0}); //no evictions should have occurred
    const std::string* value_zzz = cache.get("zzz"); //get a missing key
    CHECK_EQ(value_zzz == nullptr, true); //should return nullptr
    auto stats = cache.stats(); //get the hit, miss and eviction counts
    CHECK_EQ(stats.hits, std::size_t{2}); // "a" and "b" were hits
    CHECK_EQ(stats.misses, std::size_t{1}); // "zzz" was a miss
    CHECK_EQ(stats.evictions, std::size_t{0}); //no evictions occurred
}

//lru_capacity_zero_and_one - spec §8 item 2: the two smallest capacities
TEST(lru_capacity_zero_and_one) {
    //capacity 0 case:
    LruCache<std::string, std::string> cache_zero(0); //capacity 0 cache
    cache_zero.put("a", "value_a_test0"); //attempt to put a key in a capacity 0 cache
    CHECK_EQ(cache_zero.size(), std::size_t{0}); //size should remain 0 for capacity 0 cache
    CHECK_EQ(cache_zero.contains("a"), false); //key "a" should not be contained
    CHECK(cache_zero.get("a") == nullptr); //getting "a" should return nullptr
    //capacity 1 case:
    LruCache<std::string, std::string> cache_one(1); //capacity 1 cache
    cache_one.put("a", "value_a_test1"); //put "a" in the cache
    cache_one.put("b", "value_b_test1"); //put "b" which should evict "a"
    CHECK_EQ(cache_one.size(), std::size_t{1}); //size should be 1
    CHECK_EQ(cache_one.contains("a"), false); //"a" should have been evicted
    CHECK_EQ(cache_one.contains("b"), true); //"b" should be present
    CHECK_EQ(cache_one.keys_mru_to_lru(), (std::vector<std::string>{"b"})); //only "b" is left
	CHECK_EQ(cache_one.stats().evictions, std::size_t{1}); //exactly one eviction
}

//lru_erase_head_middle_tail - spec §8 item 2: erase from every position in the list
TEST(lru_erase_head_middle_tail) {
    LruCache<std::string, std::string> cache(5); //capacity 5 cache
    cache.put("a", "value_a"); //put "a" through "e"
    cache.put("b", "value_b");
    cache.put("c", "value_c");
    cache.put("d", "value_d");
    cache.put("e", "value_e");
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"e", "d", "c", "b", "a"})); //newest first
    CHECK_EQ(cache.erase("c"), true); //erase middle
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"e", "d", "b", "a"})); //"c" is gone, neighbors relinked
    CHECK_EQ(cache.erase("e"), true); //erase head
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"d", "b", "a"})); //head_ moved to "d"
    CHECK_EQ(cache.erase("a"), true); //erase tail
    CHECK_EQ(cache.keys_mru_to_lru(), (std::vector<std::string>{"d", "b"})); //tail_ moved to "b"
    CHECK_EQ(cache.erase("z"), false); //erase missing key
    CHECK_EQ(cache.stats().evictions, std::size_t{0}); //no evictions should have occurred
}

//bst_remove_leaf_one_child_root - spec §8 item 3: the other removal cases, the root, and duplicates
TEST(bst_remove_leaf_one_child_root) {
    MemoryIndex bst; //empty tree
    std::vector<std::uint64_t> values{50, 30, 70, 20, 40, 60, 80}; //a full tree of height 3 with 50 as the root
    for (std::uint64_t v : values) {
        //insert 50, 30, 70, 20, 40, 60, 80
        REQUIRE(bst.insert(MemoryRecord{v, "m" + std::to_string(v)}));
    }
    CHECK_EQ(bst.size(), std::size_t{7}); //all 7 inserted
    CHECK_EQ(bst.insert(MemoryRecord{50, "duplicate"}), false); //duplicate insert should return false
    CHECK_EQ(bst.size(), std::size_t{7}); //size should remain 7

    CHECK_EQ(bst.remove(20), true); //remove leaf
    CHECK_EQ(bst.size(), std::size_t{6}); //one fewer
    CHECK_EQ(bst.remove(30), true); //remove node with one child (30 only has 40 left)
    CHECK_EQ(bst.size(), std::size_t{5}); //one fewer
    CHECK_EQ(bst.remove(50), true); //remove root with two children (successor 60 takes its place)
    CHECK_EQ(bst.size(), std::size_t{4}); //one fewer

    std::vector<std::uint64_t> in_order; //ids collected in order
    bst.for_each_in_order([&](const MemoryRecord& r) { in_order.push_back(r.id); }); //walk the tree smallest id first
    CHECK_EQ(in_order, (std::vector<std::uint64_t>{40, 60, 70, 80})); //the remaining ids, still sorted
    CHECK(bst.find(50) == nullptr); //root should be gone
    CHECK_EQ(bst.remove(999), false); //remove missing id should return false
}

//bst_in_order_and_hand_drawn_height - spec §8 item 3: sorted in-order, a known height, and print two heights
TEST(bst_in_order_and_hand_drawn_height) {
    MemoryIndex small; //create a small tree for testing in-order and height
    for (std::uint64_t v : {50, 30, 70, 20}) { //insert ids in a mixed order
        REQUIRE(small.insert(MemoryRecord{v, "m" + std::to_string(v)}));
    }
    std::vector<std::uint64_t> ids; //ids collected in order
    small.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); }); //walk the tree smallest id first
    CHECK_EQ(ids, (std::vector<std::uint64_t>{20, 30, 50, 70})); //in-order gives them sorted
    CHECK_EQ(small.height(), std::size_t{3}); //hand-drawn: 50 -> 30 -> 20 is the longest path

    MemoryIndex sequential; //create a sequential tree for testing height
    for (std::uint64_t v = 1; v <= 1000; ++v) { //insert ids 1 to 1000 in order
        REQUIRE(sequential.insert(MemoryRecord{v, "m" + std::to_string(v)})); //each new id becomes a right child, so the tree is a chain
    }
    std::cout << "Sequential height: " << sequential.height() << "\n"; //print height of sequential tree
    CHECK_EQ(sequential.size(), std::size_t{1000}); //sequential tree should have 1000 nodes

    MemoryIndex shuffled; //create a shuffled tree for testing height
    std::vector<std::uint64_t> values(1000); //space for ids 1 to 1000
    std::iota(values.begin(), values.end(), 1); //fill values with 1 to 1000
    std::shuffle(values.begin(), values.end(), std::mt19937{631}); //use fixed seed for reproducibility - ensures the shuffled tree is consistent across runs
	for (std::size_t i = 0; i < values.size(); ++i) { //insert shuffled values into the tree
		REQUIRE(shuffled.insert(MemoryRecord{values[i], "m"})); //every insert should succeed (no duplicates)
	}
	CHECK(shuffled.height() < sequential.height()); //shuffled tree is much shorter
	std::cout << "bst height (n=1000): sequential=" << sequential.height() << ", shuffled=" << shuffled.height() << "\n"; //print both heights for the design log
}

//ctx_protected_items_and_over_budget - spec §8 item 4: system, pinned and recent items always survive
TEST(ctx_protected_items_and_over_budget) {
    std::vector<ContextItem> items{ //vector to hold context items for testing protected items and over budget (85 tokens total)
        {Role::System, 20, false},    //0 protected (system)
		{Role::User, 15, true},       //1 protected (pinned)
		{Role::Tool, 10, false},      //2 unprotected
		{Role::Assistant, 10, false}, //3 unprotected
		{Role::User, 15, false},      //4 protected (recent)
		{Role::Assistant, 15, false}  //5 protected (recent)
    };
    //vector now holds context items for testing protected items and over budget scenarios

    ContextPlan tight = select_context(items, 30, 2); //budget too small even for protected items (total protected = 65)
	CHECK_EQ(tight.keep, (std::vector<std::size_t>{0, 1, 4, 5})); //all protected items survive
	CHECK_EQ(tight.total_tokens, std::size_t{65}); //only the protected tokens are left
	CHECK(tight.over_budget); //still over budget after dropping every unprotected item
	ContextPlan roomy = select_context(items, 100, 2); //budget fits all 85 tokens
	CHECK_EQ(roomy.keep, (std::vector<std::size_t>{0, 1, 2, 3, 4, 5})); //nothing is dropped
	CHECK_EQ(roomy.total_tokens, std::size_t{85}); //the full total
	CHECK(!roomy.over_budget); //fits, so not over budget
}


//pol_each_policy_cases - spec §8 item 5: allow, deny and ask for each single policy
TEST(pol_each_policy_cases) {
    AllowlistPolicy allowlist({"ls"}); //only "ls" is allowed
    CommandRequest req_ls{"ls", {}, ""}; //request for "ls" command
    CommandRequest req_rm{"rm", {}, ""}; //request for "rm" command
    Decision d_ls = allowlist.evaluate(req_ls); //evaluate "ls" request against allowlist
    Decision d_rm = allowlist.evaluate(req_rm); //evaluate "rm" request against allowlist
    CHECK_EQ(d_ls.kind, Decision::Kind::Allow); // "ls" should be allowed by the allowlist
    CHECK_EQ(d_rm.kind, Decision::Kind::Deny); // "rm" should be denied by the allowlist
    CHECK_EQ(d_ls.policy, std::string("allowlist")); //policy should be "allowlist"
    CHECK_EQ(d_rm.policy, std::string("allowlist")); //policy should be "allowlist"
    CHECK(!d_ls.reason.empty()); // "ls" decision should have a non-empty reason
    CHECK(!d_rm.reason.empty()); //"rm" decision should have a non-empty reason
    ArgumentPatternPolicy arg_pattern({";", "rm -rf"}); //forbid ";" and "rm -rf" anywhere in the command line
    CommandRequest req_cat{"cat", {"a;", "b"}, ""}; //command line contains ";"
    CommandRequest req_rm_rf{"rm", {"-rf", "/"}, ""}; //command line contains "rm -rf"
    CommandRequest req_ls2{"ls", {}, ""}; //clean command with no forbidden pattern
    Decision d_cat = arg_pattern.evaluate(req_cat); //evaluate semicolon command
    Decision d_rm_rf = arg_pattern.evaluate(req_rm_rf); //evaluate "rm -rf" command
    Decision d_ls2 = arg_pattern.evaluate(req_ls2); //evaluate clean "ls" command
    CHECK_EQ(d_cat.kind, Decision::Kind::Deny); //contains ";" so it should be denied
    CHECK_EQ(d_rm_rf.kind, Decision::Kind::Deny); //contains "rm -rf" so it should be denied
    CHECK_EQ(d_ls2.kind, Decision::Kind::Allow); //no forbidden pattern so it should be allowed
    CHECK(!d_cat.reason.empty()); // "cat" decision should have a non-empty reason
    CHECK(!d_rm_rf.reason.empty()); // "rm -rf" decision should have a non-empty reason
    CHECK(!d_ls2.reason.empty()); // "ls" decision should have a non-empty reason
    ConfirmPolicy confirm({"git"}); //only "git" requires confirmation
    CommandRequest req_git{"git", {}, ""}; //request for "git" command
    CommandRequest req_ls3{"ls", {}, ""}; //request for "ls" command
    Decision d_git = confirm.evaluate(req_git); //evaluate "git" against confirm policy
    Decision d_ls3 = confirm.evaluate(req_ls3); //evaluate "ls" against confirm policy
    CHECK_EQ(d_git.kind, Decision::Kind::Ask); //"git" should ask for confirmation
    CHECK_EQ(d_ls3.kind, Decision::Kind::Allow); //"ls" should be allowed without asking
    CHECK(!d_git.reason.empty()); // "git" decision should have a non-empty reason
    CHECK(!d_ls3.reason.empty()); // "ls" decision should have a non-empty reason   
    //RateLimitPolicy with zero rate should deny any request with policy "ratelimit" and a non-empty reason
    ManualClock clock{0.0}; //start time 0 seconds
    RateLimitPolicy zero_rate(0, 10.0, clock); // zero rate, 10 seconds window, using manual clock
	Decision d8 = zero_rate.evaluate(req_ls); //evaluate the request against the zero rate limit policy
	CHECK(d8.kind == Decision::Kind::Deny); // should be denied
	CHECK_EQ(d8.policy, std::string("ratelimit")); //policy should be "ratelimit"
	CHECK(!d8.reason.empty()); //reason should be non-empty
}

//pol_nested_chain_and_empty_chain - spec §8 item 5: deny by default and nested chains
TEST(pol_nested_chain_and_empty_chain) {
    //an empty PolicyChain should Deny with policy "chain"
    //add(nullptr) should return false and size() should stay 0
    //make an inner chain holding FixedPolicy(Deny, "inner_deny"), add it to an outer chain after a FixedPolicy(Allow)
    //the outer chain should Deny and the policy should be "inner_deny" (the leaf, not "chain")
    //a chain of only Allow policies should Allow with policy "chain"
    PolicyChain empty_chain; // create an empty policy chain denies by default
    CHECK_EQ(empty_chain.size(), std::size_t{0}); // should have size 0
    CommandRequest req_ls{"ls", {}, ""}; //sample command request for chain checks
    Decision d_empty = empty_chain.evaluate(req_ls); //evaluate against the empty chain
    CHECK(d_empty.kind == Decision::Kind::Deny); // should be denied by default
    CHECK_EQ(d_empty.policy, std::string("chain")); // policy should be "chain"
    CHECK(!d_empty.reason.empty()); // reason should be non-empty

    CHECK(!empty_chain.add(nullptr)); // adding nullptr should return false
    CHECK_EQ(empty_chain.size(), std::size_t{0}); // size should still be 0 after adding nullptr

    auto inner = std::make_unique<PolicyChain>(); // create an inner chain
    REQUIRE(inner->add(std::make_unique<FixedPolicy>(Decision::Kind::Deny, "inner_deny"))); // add a FixedPolicy(Deny, "inner_deny") to the inner chain
    PolicyChain outer; // create an outer chain
    REQUIRE(outer.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "outer_allow"))); // add a FixedPolicy(Allow) to the outer chain
    REQUIRE(outer.add(std::move(inner))); // add the inner chain to the outer chain
    Decision d_outer = outer.evaluate(req_ls); //evaluate against the outer chain
    CHECK(d_outer.kind == Decision::Kind::Deny); // outer chain should Deny
    CHECK_EQ(d_outer.policy, std::string("inner_deny")); // policy should be "inner_deny" (the leaf)
    CHECK(!d_outer.reason.empty()); // reason should be non-empty

    PolicyChain only_allow; // create a chain with only Allow policies
    REQUIRE(only_allow.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "allow1"))); //add first Allow policy
    REQUIRE(only_allow.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "allow2"))); //add second Allow policy
    Decision d_allow = only_allow.evaluate(req_ls); //evaluate against the all-Allow chain
    CHECK(d_allow.kind == Decision::Kind::Allow); // should Allow
    CHECK_EQ(d_allow.policy, std::string("chain")); // policy should be "chain"
    CHECK(!d_allow.reason.empty()); // reason should be non-empty
}

//graph_chain_cycles_and_missing - spec §8 item 6: chain, diamond, self-loop, three-node cycle, missing requirement
TEST(graph_chain_cycles_and_missing) {
    std::vector<std::string> order; //variable to store the order from order_from
    std::string error; //variable to store error messages from order_from
    DepGraph chainTest; //create a chain

    for (const char* name : {"a", "b", "c"}) { //add nodes a, b, c to the chain
        REQUIRE(chainTest.add_node(name));
    }
    REQUIRE(chainTest.add_edge("a", "b")); //add edge a>b
    REQUIRE(chainTest.add_edge("b", "c")); //add edge b>c
    REQUIRE(chainTest.order_from("a", &order, &error)); //get the order from "a"
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"})); //check the expected order

    DepGraph diamondTest; //create a diamond graph
    for (const char* name : {"a", "b", "c", "d"}) { //add nodes for the diamond
        REQUIRE(diamondTest.add_node(name));
    }
    REQUIRE(diamondTest.add_edge("a", "b")); //a requires b
    REQUIRE(diamondTest.add_edge("a", "c")); //a requires c
    REQUIRE(diamondTest.add_edge("b", "d")); //b requires d
    REQUIRE(diamondTest.add_edge("c", "d")); //c also requires d (shared dependency, not a cycle)
    REQUIRE(diamondTest.order_from("a", &order, &error)); //get load order from "a"
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"})); //d appears once before b and c

    DepGraph selfLoopTest; //create a self-loop graph
    REQUIRE(selfLoopTest.add_node("a")); //add single node "a"
    REQUIRE(selfLoopTest.add_edge("a", "a")); //a requires itself
    CHECK(!selfLoopTest.order_from("a", &order, &error)); //self-loop must fail
    CHECK_EQ(error, std::string("cycle: a -> a")); //exact cycle error message

    DepGraph cyclicalTest; //create a cyclical graph
    for (const char* name : {"a", "b", "c"}) { //add nodes for three-node cycle
        REQUIRE(cyclicalTest.add_node(name));
    }
    REQUIRE(cyclicalTest.add_edge("a", "b")); //a requires b
    REQUIRE(cyclicalTest.add_edge("b", "c")); //b requires c
    REQUIRE(cyclicalTest.add_edge("c", "a")); //c requires a, closing the cycle
    CHECK(!cyclicalTest.order_from("a", &order, &error)); //cycle must fail
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a")); //exact three-node cycle message

    DepGraph missingTest; //a -> b -> gone
    REQUIRE(missingTest.add_node("a")); //add node "a"
    REQUIRE(missingTest.add_node("b")); //add node "b" (leave "gone" missing)
    REQUIRE(missingTest.add_edge("a", "b")); //a requires b
    REQUIRE(missingTest.add_edge("b", "gone")); //b requires missing skill "gone"
    CHECK(!missingTest.order_from("a", &order, &error)); //missing requirement must fail
    CHECK_EQ(error, std::string("missing: gone (required by b)")); //exact missing error message
    CHECK(!missingTest.order_from("nope", &order, &error)); //unknown root must fail
    CHECK_EQ(error, std::string("unknown: nope")); //exact unknown root message

    DepGraph disconnectedTest; //create a disconnected graph
    for (const char* name : {"a", "b", "c"}) { //add three isolated nodes
        REQUIRE(disconnectedTest.add_node(name));
    }
    REQUIRE(disconnectedTest.order_from("a", &order, &error)); //get order starting from "a"
    CHECK_EQ(order, (std::vector<std::string>{"a"})); //only "a" should be in the order since it's disconnected
}

//graph_dependents_order - spec §8 item 6: nearest first, alphabetical within a level
TEST(graph_dependents_order) {
    //build x requires base, a requires base, top requires a, top requires x
    //dependents("base") should be {"a", "x", "top"} (distance 1 sorted, then distance 2)
    //dependents of a name that is not a node but is required (a missing skill) should still work
    //add a cycle and check dependents still ends and does not include the name itself
    DepGraph g; //graph for dependents BFS tests
    REQUIRE(g.add_node("base")); //add base skill
    REQUIRE(g.add_node("a")); //add direct dependent "a"
    REQUIRE(g.add_node("x")); //add direct dependent "x"
    REQUIRE(g.add_node("top")); //add indirect dependent "top"
    REQUIRE(g.add_edge("x", "base")); //x requires base (distance 1)
    REQUIRE(g.add_edge("a", "base")); //a requires base (distance 1)
    REQUIRE(g.add_edge("top", "a")); //top requires a (distance 2)
    REQUIRE(g.add_edge("top", "x")); //top requires x (distance 2)
    std::vector<std::string> deps = g.dependents("base"); //run BFS over reversed edges from "base"
    CHECK_EQ(deps, (std::vector<std::string>{"a", "x", "top"})); //distance 1 alphabetical, then distance 2

    REQUIRE(g.add_edge("top", "ghost")); //top requires a missing skill not added as a node
    CHECK_EQ(g.dependents("ghost"), (std::vector<std::string>{"top"})); //dependents still works for missing names

    REQUIRE(g.add_edge("base", "top")); //add a cycle back from base to top
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"a", "x", "top"})); //BFS terminates and excludes "base"
}

//index_postings_once_and_timing - spec §8 item 7: postings once per document, empty cases, and print timings
TEST(index_postings_once_and_timing) {
    SkillIndex smallIndex; //small index for edge cases
    smallIndex.add(0, "table table format"); //repeated word should post doc 0 only once
    REQUIRE(smallIndex.postings("table") != nullptr); //word must be indexed
    CHECK_EQ(*smallIndex.postings("table"), (std::vector<std::size_t>{0})); //only posted once
    CHECK_EQ(smallIndex.search("", 5), (std::vector<std::size_t>{})); //empty query
    CHECK_EQ(smallIndex.search("nothing here", 5), (std::vector<std::size_t>{})); //no matching words
    CHECK_EQ(smallIndex.search("table", 0), (std::vector<std::size_t>{})); //k == 0

    //build vocabulary of words for synthetic timing tests
    // word list expanded using ai-provided list btw
    std::vector<std::string> vocab = {"woo", "whee", "wow", "whoa", "wobble",
        "table", "format", "index", "search", "query",
            "skill", "document", "vector", "string", "memory",
            "parser", "token", "graph", "node", "cache",
            "algorithm", "data", "structure", "performance", "optimization",
            "random", "test1", "test2", "test3", "AAAAAAAAAAAAAAAAAAAAAAA",
            "heap", "tree", "stack", "queue", "bucket",
            "hash", "pointer", "array", "list", "edge",
            "vertex", "cycle", "path", "depth", "breadth",
            "prefix", "suffix", "buffer", "stream", "socket",
            "thread", "mutex", "kernel", "packet", "router",
            "server", "client", "compiler", "linker", "binary",
            "policy", "chain", "audit", "allow", "deny",
            "confirm", "limit", "window", "clock", "budget",
            "context", "pinned", "recent", "system", "prompt",
            "reply", "model", "script", "replay", "workspace",
            "folder", "sandbox", "command", "summary", "report",
            "metric", "score", "ranking", "posting", "catalog",
            "apple", "banana", "cactus", "dolphin", "eclipse",
            "falcon", "glacier", "harbor", "island", "jungle",
            "kettle", "lantern", "meadow", "nebula", "orchard",
            "pebble", "quartz", "rocket", "summit", "timber",
            "umbrella", "velvet", "walnut", "zephyr", "biscuit",
            "compass", "feather", "gravel", "horizon", "mosaic"
    };
    std::mt19937 rng(623); // fixed seed for repeatable documents and queries
    std::vector<std::size_t> docCount = {100, 1000, 5000}; //document counts required by spec §8
    const int numQueries = 20; //number of queries to average over for each size
    const std::size_t docLength = 10; // number of words in each generated document
    const std::size_t queryLength = 2; //two-word queries for the benchmark

    std::vector<std::string> queries(numQueries); //same queries reused for both index and linear_search
    for (int q = 0; q < numQueries; ++q) { //generate random two-word query strings
        std::string query;
        for (std::size_t i = 0; i < queryLength; ++i) {
            if (i > 0) { //separate query words with a space
                query += " ";
            }
            query += vocab[rng() % vocab.size()]; //pick a random word from vocab
        }
        queries[q] = query; //store the generated query
    }

    std::cout << "\nDocs\tIndex Avg (ms)\tLinear Avg (ms)\n"; //table header for design log

    //benchmark across 100, 1000, and 5000 documents
    for (std::size_t dc : docCount) {
        SkillIndex index; //inverted index for this collection size
        std::vector<std::string> documents(dc); //plain document vector for linear_search
        for (std::size_t d = 0; d < dc; ++d) { //generate dc synthetic documents
            std::string doc;
            for (std::size_t w = 0; w < docLength; ++w) {
                if (w > 0) { //separate words with a space
                    doc += " ";
                }
                doc += vocab[rng() % vocab.size()]; //pick a random word from vocab
            }
            documents[d] = doc; // store document text for linear_search
            index.add(d, doc); //index document in SkillIndex
        }

        std::vector<std::vector<std::size_t>> indexResults; //save results to compare with linear_search
        auto startIndex = std::chrono::steady_clock::now(); //start timing inverted index queries
        for (const auto& query : queries) { //for all queries in the current set
            indexResults.push_back(index.search(query, 5)); //rum inverted index search
        }
        auto endIndex = std::chrono::steady_clock::now(); //stop timing inverted index queries
        double indexAvgMs = std::chrono::duration<double, std::milli>(endIndex - startIndex).count() / numQueries; //average ms per query

        //using the provided linear_search function to benchmark against the inverted index - per spec 8
        std::vector<std::vector<std::size_t>> linearResults; //save linear_search results
        auto startLinear = std::chrono::steady_clock::now(); //start timing linear_search queries
        for (const auto& query : queries) {
            linearResults.push_back(linear_search(documents, query, 5)); //run baseline linear scan
        }
        auto endLinear = std::chrono::steady_clock::now(); //stop timing linear_search queries
        double linearAvgMs = std::chrono::duration<double, std::milli>(endLinear - startLinear).count() / numQueries; //average ms per query

        for (int q = 0; q < numQueries; ++q) { //for all queries
            CHECK_EQ(indexResults[q], linearResults[q]); //verify both searches return the exact same ranking
        }

        std::cout << dc << "\t" << indexAvgMs << "\t" << linearAvgMs << "\n"; // print average ms/query for the design log
    }
}



int main(int argc, char** argv) { return mt::run_all(argc, argv); }

