// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"

#include <utility>
//Given function setup:
//~memoryindex - frees every node in the tree
MemoryIndex::~MemoryIndex() {
    //call clear() (it deletes every node and resets root_ and count_)
    clear();
}

//insert - adds a record, returns false and changes nothing if the id is already in the tree
bool MemoryIndex::insert(MemoryRecord rec) {
    bool added = false; //set to false by default
    root_ = insert_node(root_, rec, &added); //added will be set to true if the node was actually inserted
    if (added) { //if the node was actually inserted
        ++count_; //increment the count
    }
    //return the result of the insertion (true if added, false otherwise)
    return added;
}

//find - returns a pointer to the record with this id, or nullptr if it is not in the tree
const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* node = find_node(root_, id); //find the node with this id
    if (node == nullptr) { //if not found
        return nullptr; //return nullptr
    }
    return &node->rec; //otherwise return a pointer to its record
}

//remove - removes the record with this id, returns false if it is not in the tree
bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false; //set to false by default
    root_ = remove_node(root_, id, &removed); //this also works when the root itself is removed
    if (removed) { //if a node was actually removed
        --count_; //subtract one from count_
    }
    return removed; //return the result of the removal (true if removed, false otherwise)
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

//height - number of nodes on the longest root-to-leaf path
std::size_t MemoryIndex::height() const {
    return height_of(root_); //call the helper function on the root node
}

/////////

//for_each_in_order - calls fn on every record from the smallest id to the largest
void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    //call in_order(root_, fn)
    in_order(root_, fn); //traverse the tree in order starting from the root
}

//clear - removes every record
void MemoryIndex::clear() {
    //call destroy(root_) to delete every node
    destroy(root_);
    root_ = nullptr; //reset the root (so the destructor does not free the nodes a second time)
    count_ = 0; //reset the count
}

//insert_node - puts rec into the subtree rooted at n, returns the new root of that subtree
MemoryIndex::Node* MemoryIndex::insert_node(Node* n, MemoryRecord& rec, bool* added) {
    if (n == nullptr) { //first, if the current node is nullptr, this is the spot to insert the new record
        Node* created = new Node{std::move(rec), nullptr, nullptr}; //make a new leaf node holding the record (moved, not copied)
        *added = true; //mark that a new node was added
        return created; //return the newly created node to be linked by the parent
    }

    //if current node is not nullptr, compare the id to decide where to insert
    if (rec.id < n->rec.id) { //smaller ids belong in the left
        n->left = insert_node(n->left, rec, added); //insert into the left subtree and relink it
    } else if (rec.id > n->rec.id) { //while larger ids belong in the right
        n->right = insert_node(n->right, rec, added); //insert into the right subtree and relink it
    }

    //otherwise the id is already in the tree, do nothing (*added stays false)
    return n;
}

//find_node - returns the node with this id in the subtree rooted at n, or nullptr
const MemoryIndex::Node* MemoryIndex::find_node(const Node* n, std::uint64_t id) {
    if (n == nullptr) { //if n is nullptr, the id is not in the tree
        return nullptr; //so return nullptr
    }
    if (id == n->rec.id) { //if the id matches the current node
        return n; //return it
    }
    if (id < n->rec.id) { //if the id is smaller
        return find_node(n->left, id); //search the left subtree
    }
    //otherwise search the right subtree
    return find_node(n->right, id); //search the right subtree if the id is larger
}

//remove_node - removes the node with this id from the subtree rooted at n, returns the new root of that subtree
MemoryIndex::Node* MemoryIndex::remove_node(Node* n, std::uint64_t id, bool* removed) {
    if (n == nullptr) { //if n is nullptr, the id is not in the tree, *removed stays false
        return nullptr; //so return nullptr to indicate the id was not found
    }
    if (id < n->rec.id) { //if the id is smaller, search the left subtree
        n->left = remove_node(n->left, id, removed); //update the left child after removal
        return n; //n itself stays the root of this subtree
    }
    if (id > n->rec.id) { //if the id is larger, search the right subtree
        n->right = remove_node(n->right, id, removed); //update the right child after removal
        return n; //n itself stays the root of this subtree
    }

    //otherwise the id matches n->rec.id, so this is the node to remove
    *removed = true; //mark that the node to remove is found
    //case 1 (leaf) and case 2 (only a right child)
    if (n->left == nullptr) { //if there is no left child
        Node* right = n->right; //store the right child before deleting n (nullptr for a leaf)
        delete n; //free the removed node
        return right; //return to the parent replacing n with its right child
    }
     //case 2 (only a left child)
    if (n->right == nullptr) { //if there is no right child
        Node* left = n->left; //store the left child before deleting n
        delete n; //free the removed node
        return left; //return to the parent, replacing n with its left child
    }
    //case 3 (two children)
    Node* successor = min_node(n->right); //find the smallest id in the right subtree
    n->rec = successor->rec; //copy successor's record to current node
    n->right = remove_node(n->right, successor->rec.id, removed); //delete the old successor node from the right subtree
    return n; //n stays in place with the successor's record
}

//min_node - returns the node with the smallest id in the subtree rooted at n (n is not nullptr)
MemoryIndex::Node* MemoryIndex::min_node(Node* n) {
    while (n->left != nullptr) { //while the left child exists, move to the left
        n = n->left; //move down to the left child
    }
    //when the loop ends, n is the leftmost node (smallest id)
    return n; 
}

//height_of - height of the subtree rooted at n
std::size_t MemoryIndex::height_of(const Node* n) {
    if (n == nullptr) { //if n is nullptr
        return 0; //the height is 0
    }
    std::size_t left_height = height_of(n->left); //height of left subtree
    std::size_t right_height = height_of(n->right); //height of right subtree
    return 1 + (left_height > right_height ? left_height : right_height); //1 + max of left and right heights
    //(this visits every node, so it is O(n), and on sequential ids the recursion goes n calls deep)
}

//in_order - calls fn on every record in the subtree rooted at n, smallest id first
void MemoryIndex::in_order(const Node* n, const std::function<void(const MemoryRecord&)>& fn) {
    if (n == nullptr) { //if n is nullptr
        return; //then return (empty subtree)
    }
    in_order(n->left, fn); //traverse left subtree
    fn(n->rec); //apply fn to current nodes record
    in_order(n->right, fn); //traverse right subtree
}

//destroy - deletes every node in the subtree rooted at n
void MemoryIndex::destroy(Node* n) {
    if (n == nullptr) { //if n is nullptr
        return; //then return (nothing to delete)
    }
    destroy(n->left); //destroy left subtree
    destroy(n->right); //destroy right subtree
    delete n; //delete current node (post-order)
}
