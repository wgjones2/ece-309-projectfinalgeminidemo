// include/util/min_heap.h
//
// YOU IMPLEMENT (this whole file; it is a template, so the code lives in the
// header). Spec §4.1.
//
// A binary MIN-heap stored in an array (a std::vector), plus top_k(), which
// uses a size-k min-heap to pick the k largest items in O(n log k).
//
// Rules for this file:
//   * Write sift-up and sift-down yourself.
//   * Do NOT use std::priority_queue, std::make_heap / push_heap / pop_heap /
//     sort_heap, std::sort / stable_sort / partial_sort / nth_element, or
//     std::set / multiset / map / multimap (full list: spec §7.3).
//   * std::vector is fine as the storage array; std::swap, std::reverse and
//     std::pair are fine too.
//
// `Less` is a "less-than" function object, exactly like the one std::sort
// takes: less(a, b) is true when a should come before b. The heap keeps the
// SMALLEST element (by less) at the top.

#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

template <typename T, typename Less = std::less<T>>
class MinHeap {
public:
    explicit MinHeap(Less less = Less()) : less_(std::move(less)) {}

    //push - adds a value to the heap O(log(n))
    void push(T value) {
        data_.push_back(std::move(value)); //add the value to the end without copying
        sift_up(data_.size() - 1); //move the new element up into the correct place
    }

    //top - returns the smallest element without removing it, O(1)
    const T& top() const {
        if (data_.empty()) { //if the heap is empty, throw an exception
            throw std::out_of_range("MinHeap::top: empty heap");
        } //cannot read from an empty heap
        //else, return the root, data_[0]
        return data_[0]; 
    }

    //pop - removes and returns the smallest element - O(log(n))
    T pop() {
        if (data_.empty()) { //cannot pop from an empty heap
            throw std::out_of_range("MinHeap::pop: empty heap");
        }
        //else: not empty
        T result = std::move(data_[0]); //save the root before replacing it
        if (data_.size() == 1) { //if there is only one element
            data_.pop_back(); //just pop it
            return result; //and return the saved root
        }
        //else more than one:
        data_[0] = std::move(data_.back()); //move the last element to the root
        data_.pop_back(); //pop the last element
        sift_down(0); //move the new root down to the correct place
        return result; //return the saved root (the old smallest)
    }

    //size - returns the number of elements in the heap, O(1)
    std::size_t size() const noexcept { return data_.size(); }
    //empty - returns true if the heap is empty, O(1)
    bool        empty() const noexcept { return data_.empty(); }
    //clear - removes all elements from the heap, O(1)
    void        clear() noexcept { data_.clear(); }

private:
// Helper functions for maintaining the heap property:

    //data_ stores the tree level by level: root is data_[0], children of i are 2i+1 and 2i+2, parent is (i - 1) / 2
	//sift_up - moves the element at index i up while it is smaller than its parent, maintaining the heap property
    void sift_up(std::size_t i) {
        //while i is not 0 (the root has no parent, and (0 - 1) / 2 would wrap around):
        while (i != 0) {
            std::size_t parent = (i - 1) / 2; //calculate the parent index of i
            if (less_(data_[i], data_[parent])) { //if the current element is smaller than its parent
                std::swap(data_[i], data_[parent]); //swap them
                i = parent; //move i up to the parent's index
            } else {
                break; // otherwise stop, the element is in the right place
            }
        }
    }

    //sift_down - moves the element at index i down while one of its children is smaller than it
    void sift_down(std::size_t i) {
        //loop until the element is in the right place:
        while (true) {
            std::size_t left = 2 * i + 1; //index of the left child of i
            std::size_t right = 2 * i + 2; //index of the right child of i
            if (left >= data_.size()) { //if the left child does not exist
                break; // i has no children
            }
            //determine which child is smaller
            std::size_t smaller = left; //first assume the left is smaller
            //if the right child exists AND is actually smaller than the left
            if (right < data_.size() && less_(data_[right], data_[left])) {
                smaller = right; //update smaller to be the right child
            }
            //if the smaller child is smaller than current
            if (less_(data_[smaller], data_[i])) {
                std::swap(data_[smaller], data_[i]); //swap with smaller child
                i = smaller;//move i down to the smaller child's index
            } else {
                break; //otherwise stop, the element is in the right place
            }
        }
        //(always swap with the smaller child, swapping with the bigger one would put it above a smaller value)
    }
    
    //data members of the heap
    std::vector<T> data_;
    Less           less_;
};

//top_k - returns the k largest items, largest first, keeping a min-heap of at most k items, O(n log(k))
template <typename T, typename Less = std::less<T>>
std::vector<T> top_k(const std::vector<T>& items, std::size_t k, Less less = Less()) {
    //if k is 0 or items is empty
    if (k == 0 || items.empty()) {
        return {}; //return an empty vector right away (before anything calls heap.top())
    }
    //make the heap with the same comparator: MinHeap<T, Less> heap(less);
    MinHeap<T, Less> heap(less);
    for (std::size_t i = 0; i < items.size(); ++i) { //check every item in the input vector
        if (heap.size() < k) { //if that item can be added to the heap (still room)
            heap.push(items[i]); //add the item to the heap
        } else if (less(heap.top(), items[i])) { //if the current item is better than the worst in the heap
            heap.pop(); //remove the worst
            heap.push(items[i]); //add the current item
        } //otherwise skip the item
    }
    //make an empty result vector
    std::vector<T> result;
    //while the heap is not empty
    while (!heap.empty()) {
        result.push_back(heap.pop()); //push_back(heap.pop()) into result (they come out smallest first)
    } //popping gives smallest first
    //std::reverse the result so the largest is first
    std::reverse(result.begin(), result.end());
    return result; //return the top k items, largest first
}
