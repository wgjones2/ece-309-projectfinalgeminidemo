// include/util/lru_cache.h
//
// YOU IMPLEMENT (this whole file; it is a template). Spec §4.2.
//
// A fixed-capacity cache that evicts the Least Recently Used entry.
// Both get() and put() must be O(1) (expected), so it is built from two
// structures that point at the same nodes:
//
//   std::unordered_map<Key, Node*>   finds a key's node in O(1)
//   a doubly linked list of Nodes    keeps recency order:
//        head_ = most recently used ... tail_ = least recently used
//
// Rules for this file:
//   * Write the doubly linked list yourself (Node with prev/next pointers,
//     new/delete inside this class only). Do NOT use std::list, std::deque
//     or std::forward_list (don't even #include their headers), or a
//     std::vector you shift around (spec §7.3).
//   * std::unordered_map is allowed (and expected) for the key -> Node* index.
//   * No leaks, no double frees: ASan runs on every test.

#pragma once
#include <cstddef>
#include <functional>
#include <unordered_map>
#include <utility>
#include <vector>

//creating a template for the LRU cache class
//Key is the type of the cache key
//Value is the type of the cache value
//Hash is the hash function for the key, defaulting to std::hash<Key>
template <typename Key, typename Value, typename Hash = std::hash<Key>>
class LruCache {
public:
    struct Stats {
        std::size_t hits = 0;        // get() found the key
        std::size_t misses = 0;      // get() did not find the key
        std::size_t evictions = 0;   // put() removed the LRU entry to make room
    };

    // A cache holding at most `capacity` entries. Capacity 0 is legal: such a
    // cache never stores anything (every get() is a miss).
    explicit LruCache(std::size_t capacity) : capacity_(capacity) {}

    // Frees every node.
    ~LruCache() { clear(); }

    // Copying a cache of raw-pointer nodes is not needed; forbid it.
    LruCache(const LruCache&) = delete;
    LruCache& operator=(const LruCache&) = delete;
    
    //Using the simplistic naming convention for the functions: get, put, contains, erase, clear given in spec
    
    //get function - looks up a key, on a hit moves it to the front and returns its value, on a miss returns nullptr
    const Value* get(const Key& key) {
        auto it = map_.find(key); //look up without inserting on a miss
        if (it == map_.end()) { //if key is not in cache
            ++stats_.misses; //increment miss count
            return nullptr; //return nullptr which means the key was not found in the cache
        }
        Node* node = it->second; //get the pointer to the cached node
        unlink(node); //remove the node from its current position in the list
        push_front(node); //move the node to the front (most recently used)
        ++stats_.hits; //increment hit count
        return &node->value; //return a pointer to the value of the node
    }

    //put - adds or updates a key, evicting the least recently used entry if the cache is full
    void put(const Key& key, Value value) {
        if (capacity_ == 0) { //if capacity_ is 0
            return; //then do nothing and return (it never stores anything)
        }
        auto it = map_.find(key); //look the key up with map_.find(key)
        if (it != map_.end()) { //if the key is already there
            Node* node = it->second; //get the pointer to the cached node
            node->value = std::move(value); //replace node->value with the new value
            unlink(node); //unlink the node from its current position
            push_front(node); //and push to the front
            return; //no eviction thus no hit or miss counted
        }
        if (map_.size() == capacity_) { //if the cache is full
            Node* victim = tail_; //the least recently used node
            unlink(victim); //unlink the victim from the list
            map_.erase(victim->key); //remove the key from the map before deleting the node
            delete victim; //free the memory of the victim node
            ++stats_.evictions; //add one to stats_.evictions
        }
        Node* node = new Node{key, std::move(value), nullptr, nullptr}; //make the new node
        push_front(node); //push_front(the new node)
        map_[key] = node; //store the new node pointer in map_ under key
    }

    //contains - true if the key is cached, does not change recency or stats
    bool contains(const Key& key) const {
        return map_.find(key) != map_.end(); //return true if map_.find(key) is not map_.end()
    }

    //erase - removes the key if it is cached (not an eviction), returns whether it was there
    bool erase(const Key& key) {
        auto it = map_.find(key); //look the key up
        if (it == map_.end()) { //if it is not in the map then return false
            return false;
        }
        //else, it is:
        Node* node = it->second; //get the node pointer
        unlink(node); //unlink the node from the list
        map_.erase(it); //remove entry from the map
        delete node; //delete the node
        return true;
    }

    //clear - deletes every node and empties the map, stats are kept
    void clear() {
        Node* current = head_; //start at the front of the list
        //iterate through the list and delete each node
        while (current != nullptr) {
            Node* next = current->next; //save current->next in a local variable (it cannot be read after delete)
            delete current; //delete current
            current = next; //current = the saved next node
        }
        //then, after all nodes are deleted, clear the map and reset head_ and tail_
        map_.clear(); //clear the map
        head_ = nullptr; //set head_ to nullptr
        tail_ = nullptr; //set tail_ to nullptr
    }

    //size - returns the number of cached items
    std::size_t size() const noexcept { return map_.size(); }
    //capacity - returns the maximum number of items that can be cached
    std::size_t capacity() const noexcept { return capacity_; }
    //stats - returns the current cache statistics
    Stats       stats() const noexcept { return stats_; }

    // Keys from most to least recently used, by walking the list from head_.
    // Used by the tests to check your recency order.
    std::vector<Key> keys_mru_to_lru() const {
        std::vector<Key> out;
        for (Node* n = head_; n != nullptr; n = n->next) out.push_back(n->key);
        return out;
    }

private:
    //Node - represents a node in the doubly linked list
    struct Node {
        Key   key;
        Value value;
        Node* prev;
        Node* next;
    };

    //unlink - takes node n out of the list without deleting it
    void unlink(Node* n) {
        if (n->prev != nullptr) { //if the node is not the head
            n->prev->next = n->next; //then bypass n from the left
        } else { //else it is the head
            head_ = n->next; //update head_ to the next node
        }
        if (n->next != nullptr) { //if the node is not the tail
            n->next->prev = n->prev; //then bypass n from the right
        } else { //else it is the tail
            tail_ = n->prev; //update tail_ to the previous node
        }
        n->prev = nullptr; //clear n's prev and next pointers
        n->next = nullptr;
    }

    //push_front- puts node n at the front of the list as the most recently used
    void push_front(Node* n) {
        n->prev = nullptr; //set n's prev to nullptr
        n->next = head_; //set n's next to the current head
        if (head_ != nullptr) { //if the list is not empty
            head_->prev = n; //update the current head's prev to n
        } else { //if the list was empty
            tail_ = n; //update tail_ to n as well
        }
        head_ = n; //update head_ to n
    }

    //map_ and the list share the same Node pointers: map_ finds a node by key in o(1), the list keeps the recency order
    std::unordered_map<Key, Node*, Hash> map_;
    Node*       head_ = nullptr;
    Node*       tail_ = nullptr;
    std::size_t capacity_;
    Stats       stats_;
};
