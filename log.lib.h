#pragma once
/*
	# Logging Library (C++)
	By Joseph Juma

	## Version
	v1.2.7

	## About
	A single-header C++14 compatible logging library.

	## To Do
	-	Fix `_logMessage` method console branches (i.e.`LOG_LEVEL_EXPLICIT`)
		so they prepend the correct severity string.

	-	Improve `toCSV`, `toJSON` and `toXML` methods with format-specific
		escapes and more robust serialization methods.

	-	Add a function that checks if (1) a file exists, (2) a file is empty,
		and update the logic for whether `toCSV` should write a header to
		rely on that value instead of *just* whether the file exists.

	-	Both of the `*RingFileLogger` classes don't handle file-writing
		errors. So they will just keep going if a write fails, possibly
		losing data. This needs to be further explored and fixed in a later
		version.

	## Notes
	-	[Performance] To keep the various logging interfaces flexible, I had to
		use virtual inheritance. This will cause acute runtime hits based on
		pointer lookups during runtime casts to interfaces.

	-	[Reminder] You **HAVE** to use dynamic_cast<T>(...) when casting from a
		parent `Logger` class to a derived class ("down-casting") due to the
		virtual inheritance. It's annoying, and I wish it could be avoided, but
		it's the price to pay for modular interfaces and polymorphism.

	-	[Note] By the end of 1.2.7 (multithread and file-logging update) I was
		going cross-eyed. So, this is a warning: although tested, and
		spot-checked, the code around file-loggers loses elegance in favor of
		"just fucking work". Planning a refactoring once I've regained my
		sanity.

	-	[Warnings] Depending on your build system you're going to get warnings
		for innocuous behavior. For example, the mutex-locks acquired during
		several of the constructors will throw warnings in certain build sys
		for being unused; but they're being used correctly.

	## Copyright
	Copyright 2024 to 2026, Joseph Juma. All rights reserved.
*/
#ifndef LOGGING_LIBRARY__H
#define LOGGING_LIBRARY__H
/* Deps */
#include <cstdint>
#include <string>
#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <sys/stat.h>

#ifdef _WIN32
#include <Windows.h>
#else
#include <dirent.h>
#endif


/* Macros */

// Pointer Deletion Macros
#ifndef SAFE_DELETE_POINTER
#define SAFE_DELETE_POINTER(ptr) if(ptr != 0)\
{\
	delete ptr;\
	ptr = 0;\
}
#endif
#ifndef SAFE_DELETE_ARRAY
#define SAFE_DELETE_ARRAY(arr) if(arr != 0)\
{\
	delete[] arr;\
	arr = 0;\
}
#endif

/* File Functions Library */
#ifndef LOG_LIBRARY_DISABLE_FILE_FUNCS
#ifndef FILE_FUNCS_LIBRARY__H
#define FILE_FUNCS_LIBRARY__H
/* Deps */
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <cstdint>

namespace file
{
	/* Functions */

	// Input Functions
	inline int8_t read(const char* path, char*& buffer, uint64_t& length)
	{
		// Run some preliminary checks.
		if (path == 0)
		{
			return -1; // Path pointer was null.
		};

		if (buffer != 0)
		{
			return -2; // Buffer pointer wasn't null.
		};

		if (strcmp(path, "") == 0)
		{
			return -3; // Invalid path string.
		};

		// Try opening the file, and if it succeeds,
		std::ifstream file;
		file.open(path, std::ios::binary | std::ios::in | std::ios::ate);
		if (file.is_open() && file.good())
		{
			// Get the file size and set the access pointer to the start,
			length = file.tellg();
			file.seekg(0, std::ios::beg);

			// Try allocating the buffer,
			try
			{
				buffer = new char[length + 1];
			}
			// But if allocation fails,
			catch (const std::bad_alloc&)
			{
				// Close the file handle, and return an error.
				file.close();
				return -5; // Error allocating buffer.
			};

			// Otherwise, if allocated, read file into buffer,
			file.read(buffer, length);
			buffer[length] = 0;

			// Close the file handle, and return success.
			file.close();
			return 0;
		}
		// Else, if the file didn't open,
		else
		{
			// Ensure the file handle is closed, and return an error.
			file.close();
			return -4; // Error opening file.
		};
	};
	inline int8_t read(const std::string& path, std::string& data)
	{
		char* buffer = 0;
		uint64_t length = 0;

		int8_t result = file::read(path.c_str(), buffer, length);
		if (result != 0)
		{
			SAFE_DELETE_ARRAY(buffer);
			return result;
		};

		data = std::string(buffer, length);
		SAFE_DELETE_ARRAY(buffer);
		length = 0;
		return 0;
	};

	// Output Functions
	inline int8_t write(const char* path, const char* buffer, const uint64_t& length, bool append = false)
	{
		// Run some checks.
		if (path == 0)
		{
			return -1; // Null path pointer.
		};

		if (buffer == 0)
		{
			return -2; // Null buffer pointer.
		};

		// Try to open the file,
		std::ofstream file;
		file.open(path, std::ios::out | std::ios::binary | (append? std::ios::app : std::ios::ate));
		if (file.is_open() && file.good())
		{
			// Write to the file,
			file.write(buffer, length); // @dev: this might alter stream health, could improve by checking health after write?
			// @dev: This may also pose an issue for readers that don't append 0 to the end after their read, since it doesn't encode a terminating char.

			// Close the file handle, return success.
			file.close();
			
			// If there was an error...
			if (!file.good())
			{
				return -4;
			};

			// Otherwise, success!
			return 0;
		}
		// Else, if the file failed to open,
		else
		{
			// Make sure to close the handle, and return error.
			file.close();
			return -3; // Error opening file.
		};
	};
	inline int8_t write(const std::string& path, const std::string& data, bool append = false)
	{
		return write(path.c_str(), data.c_str(), data.length(), append);
	};
};
#endif
#endif

/* Ring Buffer Library */
#ifndef RING_BUFFER_STRUCT__H
#define RING_BUFFER_STRUCT__H

/* Deps */
#include <cstdlib>
#include <cstdint>
#include <initializer_list>
#include <vector>
#include <utility>
#include <mutex>

/* Macros */

// Pointer Deletion Macros
#ifndef SAFE_DELETE_POINTER
#define SAFE_DELETE_POINTER(ptr) if(ptr != 0)\
{\
	delete ptr;\
	ptr = 0;\
}
#endif
#ifndef SAFE_DELETE_ARRAY
#define SAFE_DELETE_ARRAY(arr) if(arr != 0)\
{\
	delete[] arr;\
	arr = 0;\
}
#endif

// Pointer Comparison Macros
#ifndef GET_LOWER_POINTER
#define GET_LOWER_POINTER(A, B) \
	(((uint64_t)(A) < (uint64_t)(B))? A : B)
#endif
#ifndef GET_HIGHER_POINTER
#define GET_HIGHER_POINTER(A, B) \
	(((uint64_t)(A) > (uint64_t)(B))? A : B)
#endif

#ifndef CHECK_ARE_SAME_POINTER
#define CHECK_ARE_SAME_POINTER(ptr1, ptr2)\
	(ptr1 == ptr2)
#endif
#ifndef CHECK_ARE_SAME_OBJECT
#define CHECK_ARE_SAME_OBJECT(A, B)\
	((&A) == (&B))
#endif

/* Structures */
template <typename T>
struct RingBuffer
{
	/*
		# Ring Buffer (interface)

		## About
		An abstract base-class interface for statically sized ring-buffer
		structures.
	*/

	/* Static Methods */

	// Index Methods
	inline static constexpr uint32_t calculateOffsetIndex(uint32_t _value, uint32_t _offset, uint32_t _size) noexcept
	{
		return ((static_cast<uint64_t>(_value) + _offset) % _size);
	};

	// Pointer Index Methods
	inline static constexpr uint32_t incrementPointerIndex(uint32_t _value, uint32_t _size) noexcept
	{
		return (_value == (_size - 1)) ? 0 : (_value + 1);
	};
	inline static constexpr uint32_t decrementPointerIndex(uint32_t _value, uint32_t _size) noexcept
	{
		return (_value > 0) ? (_value - 1) : (_size - 1);
	};

	// Null Value Methods
	inline static T defaultValue()
	{
		return T();
	};

	/* Methods */

	// Constructors & Destructor
	virtual ~RingBuffer() = default;

	// Size Methods
	virtual uint32_t size() const = 0;
	virtual uint32_t capacity() const = 0;

	// Access Operators
	virtual T& operator[](const uint32_t i) = 0;
	virtual T operator[](const uint32_t i) const = 0;

	// Validation Methods
	virtual bool isAllocated() const = 0;
	virtual bool isEmpty() const = 0;
	virtual bool isFull() const = 0;

	// Memory Management Methods
	virtual int8_t allocateMemory(uint32_t allocationSize) = 0;
	virtual int8_t freeMemory() = 0;

	// Element Methods
	virtual void pushFront(const T& _value) = 0;
	virtual void pushFront(T&& _value) = 0;

	virtual void pushBack(const T& _value) = 0;
	virtual void pushBack(T&& _value) = 0;

	virtual void popFront() = 0;
	virtual void popBack() = 0;

	// Clearing Methods
	virtual void clear() = 0;
	virtual void clearFull() = 0;
};

template <typename T>
struct SingleThreadRingBuffer : RingBuffer<T>
{
	/*
		# Single-Thread Ring Buffer (struct)

		## About
		A statically sized ring-buffer structure for use in single threads.

		## Notes - Known Bugs, Gotchas or Intended Undefined Behavior

		-	Using the access operator on an unallocated buffer should break.

		-	If an exception other than std::bad_alloc occurs in the
			copy-constructor, it will break.

		-	If clear is called, reference counted pointers can still be
			left in the buffer, inflating the ref count. For full wipes,
			clearFull should be used.
	*/

	/* Elements */
	T* elements;
	uint32_t head;
	uint32_t tail;

	uint32_t allocated;
	uint32_t length;

	/* Methods */

	// Constructors & Destructor
	SingleThreadRingBuffer() : elements(0), head(0), tail(0), allocated(0), length(0)
	{};
	SingleThreadRingBuffer(uint32_t _size) : SingleThreadRingBuffer()
	{
		if (_size > 0)
		{
			this->allocateMemory(_size);
		};
	};
	SingleThreadRingBuffer(const SingleThreadRingBuffer<T>& _src) : SingleThreadRingBuffer()
	{
		if (_src.isAllocated())
		{
			if (this->allocateMemory(_src.capacity()) == 0)
			{
				// Set the correct pointer indices.
				this->head = _src.head;
				this->tail = _src.tail;

				try
				{
					// Copy each element over.
					for (uint32_t i = 0; i < _src.size(); i++)
					{
						(*this)[i] = _src[i];
					};

					// Update the size.
					this->length = _src.size();
				}
				catch (const std::bad_alloc&) // @note: if uncaught a bug can arise here.
				{
					this->freeMemory();
					throw;
				};
			};
		};
	};
	SingleThreadRingBuffer(SingleThreadRingBuffer<T>&& _src) noexcept : SingleThreadRingBuffer()
	{
		this->elements = _src.elements;
		this->head = _src.head;
		this->tail = _src.tail;
		this->allocated = _src.allocated;
		this->length = _src.length;

		_src.elements = 0;
		_src.head = 0;
		_src.tail = 0;
		_src.allocated = 0;
		_src.length = 0;
	};
	virtual ~SingleThreadRingBuffer()
	{
		this->freeMemory();
	};

	// Assignment Operators
	inline SingleThreadRingBuffer<T>& operator=(const SingleThreadRingBuffer<T>& _src)
	{
		return this->copy(_src);
	};
	inline SingleThreadRingBuffer<T>& operator=(SingleThreadRingBuffer<T>&& _src) noexcept
	{
		return this->move(std::move(_src));
	};

	// Assignment Methods
	inline SingleThreadRingBuffer<T>& copy(const SingleThreadRingBuffer<T>& _src)
	{
		// If passed itself, do nothing.
		if (CHECK_ARE_SAME_OBJECT((*this), _src))
		{
			return (*this);
		};

		// If memory is allocated, clean it up.
		if (this->isAllocated())
		{
			this->freeMemory();
		};

		// If _src is allocated,
		if (_src.isAllocated())
		{
			// Allocate memory.
			if (this->allocateMemory(_src.capacity()) == 0)
			{
				// Set the correct pointer indices.
				this->head = _src.head;
				this->tail = _src.tail;

				try
				{
					// Copy each element over.
					for (uint32_t i = 0; i < _src.size(); i++)
					{
						(*this)[i] = _src[i];
					};

					// Update the size.
					this->length = _src.size();
				}
				catch (const std::bad_alloc&) // @note: if uncaught a bug can arise here.
				{
					this->freeMemory();
					throw;
				};
			};
		};

		// Return this.
		return (*this);
	};
	inline SingleThreadRingBuffer<T>& move(SingleThreadRingBuffer<T>&& _src)
	{
		// If the same object, return w/o doing anything.
		if (CHECK_ARE_SAME_OBJECT((*this), _src))
		{
			return (*this);
		};

		// Clear any prior memory.
		this->freeMemory();

		// Assign everything to this ThreadSafeRingBuffer.
		this->elements = _src.elements;
		this->head = _src.head;
		this->tail = _src.tail;
		this->allocated = _src.allocated;
		this->length = _src.length;

		// Clear the old ThreadSafeRingBuffer.
		_src.elements = 0;
		_src.head = 0;
		_src.tail = 0;
		_src.allocated = 0;
		_src.length = 0;

		// Return
		return (*this);
	};

	// Memory Management Methods
	inline int8_t allocateMemory(uint32_t allocationSize)
	{
		if ((allocationSize > 0) && (this->elements == 0))
		{
			try
			{
				// Allocate memory.
				this->elements = new T[allocationSize];

				// Setup the sizes.
				this->allocated = allocationSize;
				this->length = 0;

				// Setup the pointers.
				this->head = 0;
				this->tail = 0;

				// Success!
				return 0;
			}
			catch (const std::bad_alloc&)
			{
				return -2;
			};
		};

		return -1;
	};
	inline int8_t freeMemory()
	{
		if (this->isAllocated())
		{
			// Zero the bound pointers.
			this->head = 0;
			this->tail = 0;

			// Delete the memory.
			delete[] this->elements;
			this->elements = 0;

			// Zero the sizes.
			this->allocated = 0;
			this->length = 0;

			// Success!
			return 0;
		};

		return -1;
	}

	// Size Methods
	inline uint32_t size() const noexcept
	{
		return length;
	};
	inline uint32_t capacity() const noexcept
	{
		return allocated;
	};

	// Access Operators
	inline T& operator[](const uint32_t i)
	{
		return this->elements[RingBuffer<T>::calculateOffsetIndex(tail, i, this->allocated)];
	};
	inline T operator[](const uint32_t i) const
	{
		return this->elements[RingBuffer<T>::calculateOffsetIndex(tail, i, this->allocated)];
	};

	// Validation Methods
	inline bool isAllocated() const
	{
		return (this->elements != 0);
	};
	inline bool isEmpty() const
	{
		return (this->length == 0);
	};
	inline bool isFull() const
	{
		return (this->length == this->allocated);
	};

	// Element Methods
	inline void pushFront(const T& _value)
	{
		if (!this->isAllocated())
		{
			return;
		};

		// Calculate the new tail index.
		uint32_t newTail = 0;

		// If the buffer's empty,
		if (length == 0)
		{
			this->elements[tail] = _value;	// @note: If this throws, buffer remains in a valid state.
			this->length += 1;
		}
		// Else, if the buffer has room to grow,
		else if (this->length < this->allocated)
		{
			newTail = RingBuffer<T>::decrementPointerIndex(this->tail, this->allocated);
			this->elements[newTail] = _value; // @note: If this throws, buffer remains in a valid state.
			this->tail = newTail;
			this->length += 1;
		}
		// Otherwise, if the buffer is inelastic,
		else
		{
			// Update the tail value.
			newTail = RingBuffer<T>::decrementPointerIndex(this->tail, this->allocated);
			this->elements[newTail] = _value; // @note: If this throws, buffer remains in a valid state.

			// Update the pointer indices.
			this->head = RingBuffer<T>::decrementPointerIndex(this->head, this->allocated);
			this->tail = newTail;
		};
	};
	inline void pushFront(T&& _value)
	{
		if (!this->isAllocated())
		{
			return;
		};

		// Calculate the new tail index.
		uint32_t newTail = 0;

		// If the buffer's empty,
		if (length == 0)
		{
			this->elements[tail] = std::move(_value);	// @note: If this throws, buffer remains in a valid state.
			this->length += 1;
		}
		// Else, if the buffer has room to grow,
		else if (this->length < this->allocated)
		{
			newTail = RingBuffer<T>::decrementPointerIndex(this->tail, this->allocated);
			this->elements[newTail] = std::move(_value); // @note: If this throws, buffer remains in a valid state.
			this->tail = newTail;
			this->length += 1;
		}
		// Otherwise, if the buffer is inelastic,
		else
		{
			// Update the tail value.
			newTail = RingBuffer<T>::decrementPointerIndex(this->tail, this->allocated);
			this->elements[newTail] = std::move(_value); // @note: If this throws, buffer remains in a valid state.

			// Update the pointer indices.
			this->head = RingBuffer<T>::decrementPointerIndex(this->head, this->allocated);
			this->tail = newTail;
		};
	};

	inline void pushBack(const T& _value)
	{
		if (!this->isAllocated())
		{
			return;
		};

		// Calculate the new head.
		uint32_t newHead = 0;

		// If the buffer's empty,
		if (length == 0)
		{
			this->elements[head] = _value; // @note: If this throws, buffer remains in a valid state.
			this->length += 1;
		}
		// Else, if the buffer has room to grow,
		else if (this->length < this->allocated)
		{
			newHead = RingBuffer<T>::incrementPointerIndex(this->head, this->allocated);
			this->elements[newHead] = _value; // @note: If this throws, buffer remains in a valid state.
			this->head = newHead;
			this->length += 1;
		}
		// Otherwise, if the buffer is inelastic,
		else
		{
			// Update the head value.
			newHead = RingBuffer<T>::incrementPointerIndex(this->head, this->allocated);
			this->elements[newHead] = _value; // @note: If this throws, buffer remains in a valid state.

			// Update the pointer indices.
			this->tail = RingBuffer<T>::incrementPointerIndex(this->tail, this->allocated);
			this->head = newHead;
		};

		/*
			@note

			At start, head & tail are both 0.

			-	You can't decrement head (e.g. pop_back)
			-	You can't increment tail (e.g. pop_front)
			-	You can increment head (e.g. push_back)
			-	You can decrement tail (e.g. push_front)

			But if we push to front/back n-times (where n is the buffer size),
			then it winds up with both pointers at the same index again. This
			time though, things are a bit different.

			-	If you push, both pointers move and the size stays the same.
			-	You can only pop_back or pop_front to change size.

			Overall,

			-	Pop functions should do nothing if size is 0.
			-	Push functions should just shift everything if the size is max.
		*/
	};
	inline void pushBack(T&& _value)
	{
		if (!this->isAllocated())
		{
			return;
		};

		// Calculate the new head.
		uint32_t newHead = 0;

		// If the buffer's empty,
		if (length == 0)
		{
			this->elements[head] = std::move(_value); // @note: If this throws, buffer remains in a valid state.
			this->length += 1;
		}
		// Else, if the buffer has room to grow,
		else if (this->length < this->allocated)
		{
			newHead = RingBuffer<T>::incrementPointerIndex(this->head, this->allocated);
			this->elements[newHead] = std::move(_value); // @note: If this throws, buffer remains in a valid state.
			this->head = newHead;
			this->length += 1;
		}
		// Otherwise, if the buffer is inelastic,
		else
		{
			// Update the head value.
			newHead = RingBuffer<T>::incrementPointerIndex(this->head, this->allocated);
			this->elements[newHead] = std::move(_value); // @note: If this throws, buffer remains in a valid state.

			// Update the pointer indices.
			this->tail = RingBuffer<T>::incrementPointerIndex(this->tail, this->allocated);
			this->head = newHead;
		};
	};

	inline void popFront()
	{
		if (!this->isAllocated())
		{
			return;
		};

		// If the length is 1,
		if (length == 1)
		{
			this->elements[tail] = RingBuffer<T>::defaultValue();
			this->length -= 1;
		}
		// Else, if the length is greater than 1,
		else if (length > 1)
		{
			this->elements[tail] = RingBuffer<T>::defaultValue();
			this->tail = RingBuffer<T>::incrementPointerIndex(this->tail, this->allocated);
			length -= 1;
		};
	};
	inline void popBack()
	{
		if (!this->isAllocated())
		{
			return;
		};

		// If the length is 1,
		if (length == 1)
		{
			this->elements[head] = RingBuffer<T>::defaultValue();
			this->length -= 1;
		}
		// Else, if the length is greater than 1,
		else if (length > 1)
		{
			this->elements[head] = RingBuffer<T>::defaultValue();
			this->head = RingBuffer<T>::decrementPointerIndex(this->head, this->allocated);
			length -= 1;
		};
	};

	// Clearing Methods
	inline void clear()
	{
		/*
			## Description
			Marks the buffer as empty.

			## Notes
			-	Keep in mind, this only invalidates the current 0 element. So,
				if you're using ref-counted values this can leave them behind
				in memory. To mitigate this, use clearFull, not this.
		*/

		if (!this->isAllocated())
		{
			return;
		};

		this->elements[tail] = RingBuffer<T>::defaultValue(); // @note: If this throws, buffer remains in a valid(ish) state.
		this->tail = this->head;
		this->length = 0;
	};
	inline void clearFull()
	{
		/*
			Clears out every value from this buffer. This iterates through and
			overwrites every existing value, so this should only be used if you
			need it to do things like void counted refs.
		*/

		if (!this->isAllocated())
		{
			return;
		};

		for (uint32_t i = 0; i < this->capacity(); i++)
		{
			this->elements[i] = RingBuffer<T>::defaultValue();
		};

		this->tail = this->head;
		this->length = 0;
	};
};

template <typename T>
struct ThreadSafeRingBuffer : RingBuffer<T>
{
	/*
		# Thread Safe Ring Buffer (struct)

		## About
		A thread-safe statically sized ring-buffer structure.

		## Notes
		-	I HATE multithreading. It's obtuse, makes worse code and produces
			bug hydras.
	*/

	/* Elements */
	SingleThreadRingBuffer<T> buffer;
	mutable std::mutex ringBufferMutex;

	/* Methods */

	// Constructors & Destructor
	ThreadSafeRingBuffer() : buffer()
	{};
	ThreadSafeRingBuffer(uint32_t _size) : buffer(_size)
	{};
	ThreadSafeRingBuffer(const ThreadSafeRingBuffer<T>& _src) : ThreadSafeRingBuffer()
	{
		std::lock_guard<std::mutex> lock(_src.ringBufferMutex);
		this->buffer.copy(_src.buffer);
	};
	ThreadSafeRingBuffer(ThreadSafeRingBuffer<T>&& _src) noexcept : ThreadSafeRingBuffer()
	{
		// @note: This can except; both multithreading & move semantics together are annoying to design around.
		std::lock_guard<std::mutex> lock(_src.ringBufferMutex);
		this->buffer.move(std::move(_src.buffer));
	};
	virtual ~ThreadSafeRingBuffer()
	{};

	// Assignment Operators
	inline ThreadSafeRingBuffer<T>& operator=(const ThreadSafeRingBuffer<T>& _src)
	{
		return this->copy(_src);
	};
	inline ThreadSafeRingBuffer<T>& operator=(ThreadSafeRingBuffer<T>&& _src) noexcept
	{
		// @note: This can except; both multithreading & move semantics together are annoying to design around.
		return this->move(std::move(_src));
	};

	// Assignment Methods
	inline ThreadSafeRingBuffer<T>& copy(const ThreadSafeRingBuffer<T>& _src)
	{
		// If the same object, return w/o doing anything.
		if (CHECK_ARE_SAME_OBJECT((*this), _src))
		{
			return (*this);
		};

		// Acquire order-safe locks.
		std::lock_guard<std::mutex> lock1(GET_LOWER_POINTER(this, &_src)->ringBufferMutex);
		std::lock_guard<std::mutex> lock2(GET_HIGHER_POINTER(this, &_src)->ringBufferMutex);

		// Create a temporary buffer.
		SingleThreadRingBuffer<T> _tmp;

		// Copy _src into the buffer.
		_tmp.copy(_src.buffer);

		// If there was an error while copying,
		if (_src.buffer.isAllocated() && !_tmp.isAllocated())
		{
			return (*this);
		};

		// Otherwise it's safe to move _tmp to this.
		this->buffer.move(std::move(_tmp));

		// Return this.
		return (*this);
	};
	inline ThreadSafeRingBuffer<T>& move(ThreadSafeRingBuffer<T>&& _src)
	{
		// If the same object, return w/o doing anything.
		if (CHECK_ARE_SAME_OBJECT((*this), _src))
		{
			return (*this);
		};

		// Acquire order-safe locks.
		std::lock_guard<std::mutex> lock1(GET_LOWER_POINTER(this, &_src)->ringBufferMutex);
		std::lock_guard<std::mutex> lock2(GET_HIGHER_POINTER(this, &_src)->ringBufferMutex);

		// Move _src.buffer into this buffer.
		this->buffer.move(std::move(_src.buffer));

		// Return this.
		return (*this);
	};

	// Memory Management Methods
	inline int8_t allocateMemory(uint32_t allocationSize)
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.allocateMemory(allocationSize);
	};
	inline int8_t freeMemory()
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.freeMemory();
	};

	// Size Methods
	inline uint32_t size() const
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.size();
	};
	inline uint32_t capacity() const
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.capacity();
	};

	// Access Operators
	inline T& operator[](const uint32_t i)
	{
		return this->buffer[i];
	};
	inline T operator[](const uint32_t i) const
	{
		return this->buffer[i];
	};

	// Validation Methods
	inline bool isAllocated() const
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.isAllocated();
	};
	inline bool isEmpty() const
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.isEmpty();
	};
	inline bool isFull() const
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		return this->buffer.isFull();
	};

	// Element Methods
	inline void pushFront(const T& _value)
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.pushFront(_value);
	};
	inline void pushFront(T&& _value)
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.pushFront(std::move(_value));
	};

	inline void pushBack(const T& _value)
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.pushBack(_value);
	};
	inline void pushBack(T&& _value)
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.pushBack(std::move(_value));
	};

	inline void popFront()
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.popFront();
	};
	inline void popBack()
	{
		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.popBack();
	};

	// Clearing Methods
	inline void clear()
	{
		/*
			## Description
			Marks the buffer as empty.

			## Notes
			-	Keep in mind, this only invalidates the current 0 element. So,
				if you're using ref-counted values this can leave them behind
				in memory. To mitigate this, use clearFull, not this.
		*/

		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.clear();
	};
	inline void clearFull()
	{
		/*
			Clears out every value from this buffer. This iterates through and
			overwrites every existing value, so this should only be used if you
			need it to do things like void counted refs.
		*/

		std::lock_guard<std::mutex> lock(ringBufferMutex);
		this->buffer.clearFull();
	};
};

/* Specialized Static Methods */
template <>
inline uint32_t RingBuffer<uint32_t>::defaultValue()
{
	return 0;
};

#endif

namespace lg
{
	/* Constants */

	// Version Constants
	static const uint8_t	LOGGING_LIBRARY_VERSION_MAJOR = 1;
	static const uint8_t	LOGGING_LIBRARY_VERSION_MINOR = 2;
	static const uint16_t	LOGGING_LIBRARY_VERSION_PATCH = 7;

	/* Functions */

	// Versioning Functions
	inline constexpr const uint8_t get_logging_library_version_major() noexcept
	{
		return LOGGING_LIBRARY_VERSION_MAJOR;
	};
	inline constexpr const uint8_t get_logging_library_version_minor() noexcept
	{
		return LOGGING_LIBRARY_VERSION_MINOR;
	};
	inline constexpr const uint16_t get_logging_library_version_patch() noexcept
	{
		return LOGGING_LIBRARY_VERSION_PATCH;
	};
	
	inline const uint32_t get_logging_library_version()
	{
		uint32_t version = 0x00000000;
		version ^= get_logging_library_version_major();
		version = (version << 8) ^ get_logging_library_version_minor();
		version = (version << 16) ^ get_logging_library_version_patch();

		return version;
	};
	inline const std::string get_logging_library_version_string()
	{
		return (
			"v" +
			std::to_string(LOGGING_LIBRARY_VERSION_MAJOR) + "." +
			std::to_string(LOGGING_LIBRARY_VERSION_MINOR) + "." +
			std::to_string(LOGGING_LIBRARY_VERSION_PATCH)
		);
	};

	// Thread Id Functions
	inline uint32_t get_thread_hash()
	{
		/*
			Technically this returns the hash of the thread id, and not the id
			itself. This is because the freaking C++ standard doesn't guarantee
			any fundamental type for the thread id, and has no way to serialize
			it in C++ 14, only hash it into a size_t. Since size_t is (usually)
			a uint32_t, and we probably don't need even 32-bits of data to uid
			a thread, I'm also casting straight to a uint32_t to guarantee the
			type.
		*/
		return static_cast<uint32_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
	};

	/* Structures */

	// Log Message Structures
	struct LogMessage
	{
		/*
			# Log Message (struct)

			## About
			A structure representing a log message.

			## To Do

			-	The `toCSV()` method is super simple right now, but that
				causes a bug if a message every has quotes inside of it.
				Right now `toCSV` doesn't escape quotes in the message
				passed to it, which will cause parsing bugs in any CSV
				reader that reads it.
		*/

		/* Static Elements */
		
		// Logging Message Level Constants
		static const uint8_t MESSAGE_LEVEL_MESSAGE = 0x00;
		static const uint8_t MESSAGE_LEVEL_WARNING = 0x01;
		static const uint8_t MESSAGE_LEVEL_ERROR = 0x02;

		/* Elements */
		uint8_t level;
		uint32_t threadHash;
		std::string message;
		std::string functionName;

		/* Static Methods */
		static std::string getSeverityString(const uint8_t _level)
		{
			switch (_level)
			{
			case MESSAGE_LEVEL_MESSAGE:
				return "Message";
				break;
			case MESSAGE_LEVEL_WARNING:
				return "Warning";
				break;
			case MESSAGE_LEVEL_ERROR:
				return "Error";
				break;
			default:
				return std::to_string(_level);
				break;
			};
		};
		inline static std::string getThreadHashString(const uint32_t _threadId)
		{
			return std::to_string(_threadId);
		};

		/* Methods */

		// Constructors & Destructor
		LogMessage() : level(0), threadHash(0), message(""), functionName("")
		{};
		LogMessage(std::string&& _msg, std::string&& _fn, const uint8_t _lv = 0, const uint32_t _threadId = 0) : level(_lv), threadHash(_threadId), message(std::move(_msg)), functionName(std::move(_fn))
		{};
		LogMessage(const std::string& _msg, const std::string& _fn, uint8_t _lv = 0, const uint32_t _threadId = 0) : level(_lv), threadHash(_threadId), message(_msg), functionName(_fn)
		{};
		LogMessage(const LogMessage& src) : level(src.level), message(src.message), functionName(src.functionName), threadHash(src.threadHash)
		{};
		LogMessage(LogMessage&& src) noexcept : level(src.level), threadHash(src.threadHash), message(std::move(src.message)), functionName(std::move(src.functionName))
		{
			src.level = 0;
			src.threadHash = 0;
			src.message.clear();
			src.functionName.clear();
		};
		~LogMessage()
		{
			this->functionName.clear();
			this->message.clear();
			this->threadHash = 0;
			this->level = 0;
		};

		// Assignment Operator
		inline LogMessage& operator=(LogMessage&& B) noexcept
		{
			if (this != &B)
			{
				this->level = B.level;
				this->threadHash = B.threadHash;
				this->message = std::move(B.message);
				this->functionName = std::move(B.functionName);

				B.level = 0;
				B.threadHash = 0;
				B.message.clear();
				B.functionName.clear();
			};

			return (*this);
		};
		inline LogMessage& operator=(const LogMessage& B)
		{
			if (this != &B)
			{
				this->level = B.level;
				this->threadHash = B.threadHash;
				this->message = B.message;
				this->functionName = B.functionName;
			};
			
			return (*this);
		};

		// Serialization Methods
		inline std::string toCSV() const
		{
			return ("" +
				("\"" + getSeverityString(this->level) + "\",") +
				("\"" + this->message + "\",") +
				("\"" + this->functionName + "\",") +
				("\"" + getThreadHashString(this->threadHash) + "\"") +
				"\n");
		};
		inline std::string toJSON() const
		{
			return ("{" +
				("\"level\":\"" + getSeverityString(this->level) + "\",") +
				("\"message\":\"" + this->message + "\",") +
				("\"functionName\":\"" + this->functionName + "\",") +
				("\"threadHash\":\"" + getThreadHashString(this->threadHash) + "\"") +
				"}");
		};
		inline std::string toXML() const
		{
			return ("<LogMessage>" + 
				("<Level>" + getSeverityString(this->level) + "</Level>") +
				("<Message>" + this->message + "</Message>") +
				("<FunctionName>" + this->functionName + "</FunctionName>") +
				("<ThreadId>" + getThreadHashString(this->threadHash) + "</ThreadId>") +
				"</LogMessage>");
		};
	};

	// Logging Level Structures
	struct LoggingLevel
	{
		/*
			# Log Level (struct)

			## About
			Object representing the logging level.
		*/

		/* Static Elements */

		// Logging Behavior Constants
		static const uint8_t LOG_LEVEL_INVALID = 0x00;
		static const uint8_t LOG_LEVEL_INTERNAL = 0x01;
		static const uint8_t LOG_LEVEL_EXPLICIT = 0x02;

		/* Elements */
		uint8_t value;

		/* Methods */

		// Constructors & Destructor
		LoggingLevel(uint8_t _level = LOG_LEVEL_INVALID) : value(_level)
		{};
		LoggingLevel(const LoggingLevel& _src) = default;
		LoggingLevel(LoggingLevel&& _src) noexcept : value(std::move(_src.value))
		{};
		virtual ~LoggingLevel()
		{
			value = LOG_LEVEL_INVALID;
		};

		// Assignment Operators
		inline LoggingLevel& operator=(const LoggingLevel& _src)
		{
			value = _src.value;
			return (*this);
		};
		inline LoggingLevel& operator=(LoggingLevel&& _src) noexcept
		{
			value = _src.value;
			_src.value = LOG_LEVEL_INVALID;
			return (*this);
		};

		// Bitwise Operators
		inline uint8_t operator&(uint8_t _mask) const noexcept
		{
			return (value & _mask);
		};
	};

	// Logging Interface Structures
	struct Logger
	{
		/*
			# Logger (interface)

			## About
			An abstract interface for log managing structures.
		*/

		/* Methods */

		// Constructors & Destructor
		virtual ~Logger() = default; // Here because of virtual inheritance.

		// Metadata Methods
		virtual uint32_t size() const = 0;

		// Utility Methods
		virtual void clear() = 0;

		// Message Logging Methods
		virtual void logMessage(std::string&& _msg, std::string&& _fn) = 0;
		virtual void logMessage(const std::string& _msg, const std::string& _fn) = 0;

		// Warning Logging Methods
		virtual void logWarning(std::string&& _msg, std::string&& _fn) = 0;
		virtual void logWarning(const std::string& _msg, const std::string& _fn) = 0;

		// Error Logging Methods
		virtual void logError(std::string&& _msg, std::string&& _fn) = 0;
		virtual void logError(const std::string& _msg, const std::string& _fn) = 0;

		// Serialization Methods
		virtual std::string toCSV(const bool _header = true) const = 0;
		virtual std::string toJSON() const = 0;
		virtual std::string toXML() const = 0;
	};
	struct GraduatedLogger : virtual Logger
	{
		/*
			# Graduated Logger (interface)

			## About
			An abstract interface for loggers with multiple levels for
			logging.
		*/

		/* Methods */

		// Constructors & Destructor
		virtual ~GraduatedLogger() = default; // Here because of virtual inheritance.

		// Logging Level Methods
		virtual void setLoggingLevel(const uint8_t _level) = 0;
		virtual uint8_t getLoggingLevel() const = 0;
	};
	struct FileLogger : virtual Logger
	{
		/*
			# Filoe Logger (interface)

			## About
			An abstract interface for loggers which can write to an on-disk
			file.
		*/

		/* Methods */

		// Constructors & Destructor
		virtual ~FileLogger() = default; // Here because of virtual inheritance.

		// File Writing Methods
		virtual int8_t writeToFile(const bool _flushAfterWriting = true) = 0;
		virtual int8_t writeToFile(const char* _filepath, const bool _flushAfterWriting = true) = 0;
		virtual int8_t writeToFile(const std::string& _filepath, const bool _flushAfterWriting = true) = 0;
		virtual int8_t writeToFile(std::string&& _filepath, const bool _flushAfterWriting = true) = 0;
	};

	// Vector Based Logging Structures
	struct VectorLogger : GraduatedLogger
	{
		/*
			# Vector Logger (struct)

			## About
			A simple std::vector based logger class.

			## Notes

			-	[Reminder] Anything you implement in here should ideally be
				thread safe, unless immediately overriden in ThreadSafeVectorLogger.

			-	Due to the above, no methods implemented in this class should
				directly touch the members here, except for the constructors
				and destructor.
		*/

		/* Elements */
		LoggingLevel loggingLevel;
		std::vector<LogMessage> logs;

		/* Methods */

		// Constructors & Destructor
		VectorLogger(const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : loggingLevel(_level)
		{};
		VectorLogger(const VectorLogger& _src) : loggingLevel(_src.loggingLevel)
		{
			this->logs.clear();
			for (const LogMessage& _log : _src.logs)
			{
				this->logs.push_back(_log);
			};
		};
		VectorLogger(VectorLogger&& _src) noexcept : loggingLevel(std::move(_src.loggingLevel)), logs(std::move(_src.logs))
		{
			_src.loggingLevel = LoggingLevel::LOG_LEVEL_INVALID;
			_src.logs.clear();
		};
		virtual ~VectorLogger()
		{
			this->logs.clear();
		};

		// Internal Logging Methods
		virtual void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) = 0;
		virtual void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) = 0;

		// Message Logging Methods
		inline void logMessage(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_MESSAGE);
		};
		inline void logMessage(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_MESSAGE);
		};

		// Warning Logging Methods
		inline void logWarning(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_WARNING);
		};
		inline void logWarning(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_WARNING);
		};

		// Error Logging Methods
		inline void logError(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_ERROR);
		};
		inline void logError(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_ERROR);
		};

		// Iterator Methods
		inline std::vector<LogMessage>::iterator begin()
		{
			return this->logs.begin();
		};
		inline std::vector<LogMessage>::const_iterator begin() const
		{
			return this->logs.begin();
		};

		inline std::vector<LogMessage>::iterator end()
		{
			return this->logs.end();
		};
		inline std::vector<LogMessage>::const_iterator end() const
		{
			return this->logs.end();
		};
	};
	struct SingleThreadVectorLogger : VectorLogger
	{
		/*
			# Single-Thread Vector Logger (struct)

			## About
			An std::vector based logger for use in single-threaded
			applications.

			## Notes
			-	I've swapped the log-level checks to runtime from compile-time as
				it gives us multiple benefits for a small runtime hit. Though
				given this might be called a large number of very frequent times
				it may need reversion. So I made this note as a reminder if you
				are running into logging slowing down your app.
		*/

		/* Methods */

		// Constructors & Destructor
		SingleThreadVectorLogger(const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : VectorLogger(_level)
		{};
		SingleThreadVectorLogger(const SingleThreadVectorLogger& src) : VectorLogger(src)
		{};
		SingleThreadVectorLogger(SingleThreadVectorLogger&& src) noexcept : VectorLogger(std::move(src))
		{};
		virtual ~SingleThreadVectorLogger()
		{};

		// Assignment Operators
		inline SingleThreadVectorLogger& operator=(const SingleThreadVectorLogger& B)
		{
			if (this != &B)
			{
				this->loggingLevel = B.loggingLevel;
				this->logs = B.logs;
			};

			return (*this);
		};
		inline SingleThreadVectorLogger& operator=(SingleThreadVectorLogger&& B) noexcept
		{
			if (this != &B)
			{
				this->loggingLevel = std::move(B.loggingLevel);
				this->logs = std::move(B.logs);

				B.loggingLevel = LoggingLevel::LOG_LEVEL_INVALID;
				B.logs.clear();
			};

			return (*this);
		};

		// Metadata Methods
		inline uint32_t size() const override
		{
			return static_cast<uint32_t>(this->logs.size());
		};

		// Utility Methods
		inline void clear() override
		{
			this->logs.clear();
		};
		
		// Internal Message Logging Methods
		inline void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.push_back(LogMessage(std::move(_msg), std::move(_fn), _messageLevel));
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};
		inline void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.push_back(LogMessage(_msg, _fn, _messageLevel));
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};

		// Logging Level Methods
		inline void setLoggingLevel(const uint8_t _level) override
		{
			loggingLevel = _level;
		};
		inline uint8_t getLoggingLevel() const override
		{
			return loggingLevel.value;
		};

		// Serialization Methods
		inline std::string toCSV(const bool header = true) const override
		{
			std::string csv = (header) ? "level, message, functionName, threadHash\n" : "";
			for (const LogMessage& _log : this->logs)
			{
				csv += _log.toCSV();
			};
			return csv;
		};
		inline std::string toJSON() const override
		{
			std::string json = "[";
			for (uint32_t i = 0; i < this->logs.size(); i++)
			{
				json += this->logs[i].toJSON();
				if ((i + 1) < this->logs.size())
				{
					json += ",";
				};
			};
			json += ']';
			return json;
		};
		inline std::string toXML() const override
		{
			std::string xml = "<Logs>";
			for (const LogMessage& _log : this->logs)
			{
				xml += _log.toXML();
			};
			xml += "</Logs>";
			return xml;
		};
	};
	struct ThreadSafeVectorLogger : GraduatedLogger
	{
		/*
			# Thread-Safe Vector Logger (struct)

			## About
			A thread-safe std::vector based logging structure. Employs
			mutexes for multithreading safe logging. Derive from this class
			if you want to implement thread safe logging.

			## Notes

			-	The serialization methods can theoretically be improved with an
				advanced implementation. By swapping the underlying std::vector
				with a more modular list, serialization could lock only the
				list elements already logged up to a pointer, while other
				threads can still append to the list. Kind of heavy for right
				now though, so I'm leaving this comment.

			-	[Reminder] Because of how this structure manages its mutex
				locking, only single logging calls can be guaranteed to not be
				interrupted by other threads.

			-	[Reminder] Use this->loggerMutex to lock this entire structure
				for multi-call logging.

			-	[Reminder] The access operator[] doesn't lock the mutex. This
				is to prevent accidental nested deadlock. So when accessing
				this logger using that, remember to lock the mutex first.
		*/

		/* Elements */
		mutable std::mutex logsMutex;			// Controls access to this->logger
		mutable std::mutex loggingLevelMutex;	// Controls access to this->loggingLevel
		mutable std::mutex loggerMutex;			// Controls access to this logger

		SingleThreadVectorLogger logger;

		/* Methods */

		// Constructors & Destructor
		ThreadSafeVectorLogger(const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : GraduatedLogger(), logger(_level)
		{};
		ThreadSafeVectorLogger(const ThreadSafeVectorLogger& _src) : GraduatedLogger(), logger()
		{
			std::lock_guard<std::mutex> logsLock(_src.logsMutex);
			std::lock_guard<std::mutex> loggingLevelLock(_src.loggingLevelMutex);

			this->logger = _src.logger;
		};
		ThreadSafeVectorLogger(ThreadSafeVectorLogger&& _src) : GraduatedLogger(), logger()
		{
			std::lock_guard<std::mutex> logsLock(_src.logsMutex);
			std::lock_guard<std::mutex> loggingLevelLock(_src.loggingLevelMutex);

			this->logger = std::move(_src.logger);
		};
		virtual ~ThreadSafeVectorLogger()
		{};

		// Metadata Methods
		inline uint32_t size() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.size();
		};

		// Utility Methods
		inline void clear() override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			this->logger.clear();
		};

		// Internal Logging Methods
		void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);

			// Log the message.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.push_back(LogMessage(std::move(_msg), std::move(_fn), _messageLevel, get_thread_hash()));
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};
		void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);

			// Log the messages.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.push_back(LogMessage(_msg, _fn, _messageLevel, get_thread_hash()));
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};

		// Message Logging Methods
		inline void logMessage(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_MESSAGE);
		};
		inline void logMessage(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_MESSAGE);
		};

		// Warning Logging Methods
		inline void logWarning(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_WARNING);
		};
		inline void logWarning(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_WARNING);
		};

		// Error Logging Methods
		inline void logError(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_ERROR);
		};
		inline void logError(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_ERROR);
		};

		// Logging Level Methods
		inline void setLoggingLevel(const uint8_t _level)
		{
			std::lock_guard<std::mutex> lock(loggingLevelMutex);
			this->logger.setLoggingLevel(_level);
		};
		inline uint8_t getLoggingLevel() const
		{
			std::lock_guard<std::mutex> lock(loggingLevelMutex);
			return this->logger.getLoggingLevel();
		};

		// Logger Mutex Methods
		inline std::mutex& getLoggerMutex()
		{
			return this->loggerMutex;
		};

		// Serialization Methods
		inline std::string toCSV(const bool _header = true) const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toCSV(_header);
		};
		inline std::string toJSON() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toJSON();
		};
		inline std::string toXML() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toXML();
		};
	};

	// Ring Buffer Based Logging Structures
	struct RingLogger : GraduatedLogger
	{
		/*
			# Ring Buffer Logger (struct)

			## About
			@placeholder
		*/

		/* Elements */
		LoggingLevel loggingLevel;
		SingleThreadRingBuffer<LogMessage> logs;

		/* Methods */

		// Constructors & Destructor
		RingLogger(const uint32_t _size = 16, const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : loggingLevel(_level), logs(_size)
		{};
		RingLogger(const RingLogger& _src) : loggingLevel(_src.loggingLevel), logs(_src.logs)
		{};
		RingLogger(RingLogger&& _src) noexcept : loggingLevel(std::move(_src.loggingLevel)), logs(std::move(_src.logs))
		{};
		virtual ~RingLogger()
		{
			this->logs.clearFull();
		};

		// Internal Logging Methods
		virtual void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) = 0;
		virtual void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) = 0;

		// Message Logging Methods
		inline void logMessage(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_MESSAGE);
		};
		inline void logMessage(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_MESSAGE);
		};

		// Warning Logging Methods
		inline void logWarning(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_WARNING);
		};
		inline void logWarning(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_WARNING);
		};

		// Error Logging Methods
		inline void logError(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_ERROR);
		};
		inline void logError(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_ERROR);
		};
	};
	struct SingleThreadRingLogger : RingLogger
	{
		/*
			# Single-Thread Ring Logger (struct)
		*/

		/* Methods */

		// Constructors & Destructor
		SingleThreadRingLogger(const uint32_t _size = 16, const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : RingLogger(_size, _level)
		{};
		SingleThreadRingLogger(const SingleThreadRingLogger& _src) : RingLogger(_src)
		{};
		SingleThreadRingLogger(SingleThreadRingLogger&& _src) noexcept : RingLogger(std::move(_src))
		{};
		virtual ~SingleThreadRingLogger()
		{};

		// Assignment Operators
		inline SingleThreadRingLogger& operator=(const SingleThreadRingLogger& _src)
		{
			this->loggingLevel = _src.loggingLevel;
			this->logs = _src.logs;

			return (*this);
		};
		inline SingleThreadRingLogger& operator=(SingleThreadRingLogger&& _src) noexcept
		{
			if (this == &_src)
			{
				return (*this);
			};

			this->loggingLevel = std::move(_src.loggingLevel);
			this->logs = std::move(_src.logs);

			_src.loggingLevel.value = LoggingLevel::LOG_LEVEL_INVALID;
			_src.logs.clearFull();

			return (*this);
		};

		// Metadata Methods
		inline uint32_t size() const override
		{
			return this->logs.size();
		};

		// Utility Methods
		inline void clear() override
		{
			this->logs.clear();
		};

		// Internal Message Logging Methods
		inline virtual  void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.pushBack(LogMessage(std::move(_msg), std::move(_fn), _messageLevel));
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};
		inline virtual  void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.pushBack(LogMessage(_msg, _fn, _messageLevel));
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};

		// Logging Level Methods
		inline void setLoggingLevel(const uint8_t _level) override
		{
			loggingLevel = _level;
		};
		inline uint8_t getLoggingLevel() const override
		{
			return loggingLevel.value;
		};

		// Serialization Methods
		inline std::string toCSV(const bool header = true) const override
		{
			std::string csv = (header) ? "level, message, functionName, threadHash\n" : "";
			for (uint32_t i = 0; i < this->logs.size(); i++)
			{
				csv += this->logs[i].toCSV();
			};
			return csv;
		};
		inline std::string toJSON() const override
		{
			std::string json = "[";
			for (uint32_t i = 0; i < this->logs.size(); i++)
			{
				json += this->logs[i].toJSON();

				if ((i + 1) < this->logs.size())
				{
					json += ",";
				};
			};
			json += ']';
			return json;
		};
		inline std::string toXML() const override
		{
			std::string xml = "<Logs>";
			for (uint32_t i = 0; i < this->logs.size(); i++)
			{
				xml += this->logs[i].toXML();
			};
			xml += "</Logs>";
			return xml;
		};
	};
	struct ThreadSafeRingLogger : GraduatedLogger
	{
		/*
			# Thread-Safe Ring Logger (struct)

			## About
			@placeholder

			## Notes
			-	In progress structure. Do not use unless you've read this code!
		*/

		/* Elements */
		mutable std::mutex logsMutex;			// Controls access to this->logger
		mutable std::mutex loggingLevelMutex;	// Controls access to this->loggingLevel
		mutable std::mutex loggerMutex;			// Controls access to this logger

		SingleThreadRingLogger logger;

		/* Methods */
		
		// Constructors & Destructor
		ThreadSafeRingLogger(const uint32_t _size = 16, const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : GraduatedLogger(), logger(_size, _level)
		{};
		ThreadSafeRingLogger(const ThreadSafeRingLogger& _src) : GraduatedLogger(), logger(0)
		{
			std::lock_guard<std::mutex> logsLock(_src.logsMutex);
			std::lock_guard<std::mutex> loggingLevelLock(_src.loggingLevelMutex);

			this->logger = _src.logger;
		};
		ThreadSafeRingLogger(ThreadSafeRingLogger&& _src) : GraduatedLogger(), logger(0)
		{
			std::lock_guard<std::mutex> logsLock(_src.logsMutex);
			std::lock_guard<std::mutex> loggingLevelLock(_src.loggingLevelMutex);

			this->logger = std::move(_src.logger);
		};
		virtual ~ThreadSafeRingLogger()
		{};

		// Metadata Methods
		inline uint32_t size() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.size();
		};

		// Utility Methods
		inline void clear() override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			this->logger.clear();
		};

		// Internal Logging Methods
		inline virtual void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);

			// Log the message.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.pushBack(LogMessage(std::move(_msg), std::move(_fn), _messageLevel, get_thread_hash()));
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};
		inline virtual void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);

			// Log the message.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.pushBack(LogMessage(_msg, _fn, _messageLevel, get_thread_hash()));
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};

		// Message Logging Methods
		inline void logMessage(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_MESSAGE);
		};
		inline void logMessage(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_MESSAGE);
		};

		// Warning Logging Methods
		inline void logWarning(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_WARNING);
		};
		inline void logWarning(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_WARNING);
		};

		// Error Logging Methods
		inline void logError(std::string&& _msg, std::string&& _fn) override
		{
			this->_logMessage(std::move(_msg), std::move(_fn), LogMessage::MESSAGE_LEVEL_ERROR);
		};
		inline void logError(const std::string& _msg, const std::string& _fn) override
		{
			this->_logMessage(_msg, _fn, LogMessage::MESSAGE_LEVEL_ERROR);
		};
	
		// Logging Level Methods
		inline void setLoggingLevel(const uint8_t _level)
		{
			std::lock_guard<std::mutex> lock(loggingLevelMutex);
			this->logger.setLoggingLevel(_level);
		};
		inline uint8_t getLoggingLevel() const
		{
			std::lock_guard<std::mutex> lock(loggingLevelMutex);
			return this->logger.getLoggingLevel();
		};

		// Logger Mutex Methods
		inline std::mutex& getLoggerMutex()
		{
			return this->loggerMutex;
		};

		// Serialization Methods
		inline std::string toCSV(const bool _header = true) const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toCSV(_header);
		};
		inline std::string toJSON() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toJSON();
		};
		inline std::string toXML() const override
		{
			std::lock_guard<std::mutex> _guard(logsMutex);
			return this->logger.toXML();
		};
	};

	// File Logging Structures
	template <typename T>
	struct FileLoggerBase : FileLogger, T
	{
		/*
			# File Logger (interface)

			## About
			An abstract template implementing the core behavior for a
			logging structure which writes contents to an on-disk file.

			## Notes
			-	[Virtual Inheritance] I've explicitly overriden each class from
				the virtual base-class of `FileLogger` (i.e. `Logger`) herein
				to stop warnings around method dominance and remove ambiguity
				around the definition of methods.

			-	The move constructors can except depending on `T` so I've left
				them without `noexcept` annotations.
		*/

		/* Elements */
		std::string filepath;

		/* Static Methods */
		inline const bool fileExists(const std::string& _path)
		{
			struct stat info;
			if (stat(_path.c_str(), &info) != 0)
			{
				return false;
			};

			#ifdef _WIN32
			return ((info.st_mode & _S_IFREG) != 0);
			#else
			return S_ISREG(info.st_mode);
			#endif
		};

		/* Methods */

		// Constructors & Destructor
		template <typename... Args>
		FileLoggerBase(const std::string& _filepath = "", Args&&... args) : T(std::forward<Args>(args)...), filepath(_filepath)
		{};
		FileLoggerBase(const FileLoggerBase<T>& _src) : T(_src), filepath(_src.getFilepath()) // Calls the method because in multithread classes, they lock filepath.
		{};
		FileLoggerBase(FileLoggerBase&& _src) : T(std::move(_src)), filepath(_src.getFilepath())  // Calls the method because in multithread classes, they lock filepath.
		{};
		virtual ~FileLoggerBase()
		{
			this->filepath.clear();
		};
	
		// Filepath Methods
		inline virtual void setFilepath(const std::string& _filepath)
		{
			this->filepath = _filepath;
		};
		inline virtual void setFilepath(std::string&& _filepath)
		{
			this->filepath = std::move(_filepath);
		};
		inline virtual std::string getFilepath() const
		{
			return this->filepath;
		};

		// File Writing Methods
		inline virtual int8_t writeToFile(const bool _flushAfterWriting = true) override
		{
			// Check if the file exists.
			const bool _append = fileExists(this->filepath);

			// Populate the data string.
			std::string data = this->toCSV(!_append);

			// Write to disk.
			if (file::write(this->filepath, data, _append) != 0)
			{
				return -1;
			};

			// Flush the container.
			if (_flushAfterWriting)
			{
				this->clear();
			};

			return 0;
		};
		
		inline virtual int8_t writeToFile(const char* _filepath, const bool _flushAfterWriting = true) override
		{
			if (_filepath == 0)
			{
				return -1;
			};

			return this->writeToFile(std::string(_filepath), _flushAfterWriting);
		};
		inline virtual int8_t writeToFile(const std::string& _filepath, const bool _flushAfterWriting = true) override
		{
			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->setFilepath(_filepath);
			};

			// Write and flush.
			if (this->writeToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			return 0;
		};
		inline virtual int8_t writeToFile(std::string&& _filepath, const bool _flushAfterWriting = true) override
		{
			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->setFilepath(std::move(_filepath));
			};

			// Write and flush.
			if (this->writeToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			return 0;
		};

		// Metadata Methods
		inline uint32_t size() const override
		{
			return T::size();
		};

		// Utility Methods
		inline void clear() override
		{
			return T::clear();
		};

		// Message Logging Methods
		inline void logMessage(std::string&& _msg, std::string&& _fn) override
		{
			T::logMessage(std::move(_msg), std::move(_fn));
		};
		inline void logMessage(const std::string& _msg, const std::string& _fn) override
		{
			T::logMessage(_msg, _fn);
		};

		// Warning Logging Methods
		inline void logWarning(std::string&& _msg, std::string&& _fn) override
		{
			T::logWarning(std::move(_msg), std::move(_fn));
		};
		inline void logWarning(const std::string& _msg, const std::string& _fn) override
		{
			T::logWarning(_msg, _fn);
		};

		// Error Logging Methods
		inline void logError(std::string&& _msg, std::string&& _fn) override
		{
			T::logError(std::move(_msg), std::move(_fn));
		};
		inline void logError(const std::string& _msg, const std::string& _fn) override
		{
			T::logError(_msg, _fn);
		};

		// Serialization Methods
		inline std::string toCSV(const bool _header = true) const override
		{
			return T::toCSV(_header);
		};
		inline std::string toJSON() const override
		{
			return T::toJSON();
		};
		inline std::string toXML() const override
		{
			return T::toXML();
		};
	};

	// Vector Based File Logging Structures
	struct SingleThreadVectorFileLogger : FileLoggerBase<SingleThreadVectorLogger>
	{
		/*
			# Single-Thread Vector File Logger (interface)

			## About
			A single-thread std::vector based logging structure which can write
			to an on-disk file.

			## Notes
			-	The class inheritance here became a tad bit labyrinthine.
		*/

		/* Methods */

		// Constructors & Destructor
		SingleThreadVectorFileLogger(const std::string& _filepath = "", const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : FileLoggerBase<SingleThreadVectorLogger>(_filepath, _level)
		{};
		SingleThreadVectorFileLogger(const SingleThreadVectorFileLogger& _src) : FileLoggerBase<SingleThreadVectorLogger>(_src)
		{};
		SingleThreadVectorFileLogger(SingleThreadVectorFileLogger&& _src) noexcept : FileLoggerBase<SingleThreadVectorLogger>(std::move(_src))
		{};
		virtual ~SingleThreadVectorFileLogger()
		{};
	};
	struct ThreadSafeVectorFileLogger : FileLoggerBase<ThreadSafeVectorLogger>
	{
		/*
			# Thread-Safe Vector File Logger (interface)

			## About
			A thread-safe std::vector based logging structure, which can write
			data to an on-disk file. Employs mutexes for multithreading safe
			logging. Derive from this class if you want to implement thread
			safe logging.
		*/

		/* Elements */
		mutable std::mutex filepathMutex;

		/* Methods */

		// Constructors & Destructor
		ThreadSafeVectorFileLogger(const std::string& _filepath = "", const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : FileLoggerBase<ThreadSafeVectorLogger>(_filepath, _level)
		{};
		ThreadSafeVectorFileLogger(const ThreadSafeVectorFileLogger& _src) : FileLoggerBase<ThreadSafeVectorLogger>(_src)
		{};
		ThreadSafeVectorFileLogger(ThreadSafeVectorFileLogger&& _src) : FileLoggerBase<ThreadSafeVectorLogger>(std::move(_src))
		{};
		virtual ~ThreadSafeVectorFileLogger()
		{};

		// Mutex Methods
		inline std::mutex& getFilepathMutex()
		{
			return filepathMutex;
		};

		// Filepath Methods
		inline void setFilepath(const std::string& _filepath) override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			this->filepath = _filepath;
		};
		inline void setFilepath(std::string&& _filepath) override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			this->filepath = std::move(_filepath);
		};
		inline std::string getFilepath() const override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			return this->filepath;
		};

		// File Writing Methods
		inline virtual int8_t _lockFreeWriteToFile(const bool _flushAfterWriting = true)
		{
			// Check if the file exists.
			const bool _append = fileExists(this->filepath);

			// Populate the data string.
			std::string data = this->logger.toCSV(!_append);

			// Write to disk.
			if (file::write(this->filepath, data, _append) != 0)
			{
				return -1;
			};

			// Flush the container.
			if (_flushAfterWriting)
			{
				this->logger.clear();
			};

			// Success!
			return 0;
		};
		inline virtual int8_t writeToFile(const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// Perform the write.
			return _lockFreeWriteToFile(_flushAfterWriting);
		};

		inline virtual int8_t writeToFile(const char* _filepath, const bool _flushAfterWriting = true) override
		{
			return FileLoggerBase<ThreadSafeVectorLogger>::writeToFile(_filepath, _flushAfterWriting);
		};
		inline virtual int8_t writeToFile(const std::string& _filepath, const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->filepath = _filepath;
			};

			// Write and flush.
			if (_lockFreeWriteToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			// Success!
			return 0;
		};
		inline virtual int8_t writeToFile(std::string&& _filepath, const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->filepath = std::move(_filepath);
			};

			// Write and flush.
			if (_lockFreeWriteToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			// Success!
			return 0;
		};
	};

	// Ring Buffer Based File Logging Structures
	struct SingleThreadRingFileLogger : FileLoggerBase<SingleThreadRingLogger>
	{
		/*
			# Single-Thread Ring File Logger (interface)

			## About
			A single-thread ring buffer based logging structure which can write
			to an on-disk file.

			## Notes
			@placeholder
		*/

		/* Methods */

		// Constructors & Destructor
		SingleThreadRingFileLogger(const std::string& _filepath = "", const uint32_t _size = 64, const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : FileLoggerBase<SingleThreadRingLogger>(_filepath, _size, _level)
		{};
		SingleThreadRingFileLogger(const SingleThreadRingFileLogger& _src) : FileLoggerBase<SingleThreadRingLogger>(_src)
		{};
		SingleThreadRingFileLogger(SingleThreadRingFileLogger&& _src) noexcept : FileLoggerBase<SingleThreadRingLogger>(std::move(_src))
		{};
		virtual ~SingleThreadRingFileLogger()
		{};

		// Internal Message Logging Methods
		inline void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.pushBack(LogMessage(std::move(_msg), std::move(_fn), _messageLevel));

				if (this->logs.isFull())
				{
					// @todo - Figure out error handling here. Right now it just continues on.
					this->writeToFile(true);
				};
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};
		inline void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) override
		{
			if ((loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logs.pushBack(LogMessage(_msg, _fn, _messageLevel));
				
				if (this->logs.isFull())
				{
					// @todo - Figure out error handling here. Right now it just continues on.
					this->writeToFile(true);
				};
			}
			else if ((loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << "[Message] in " << _fn << "():" << _msg << "\n";
			};
		};
	};
	struct ThreadSafeRingFileLogger : FileLoggerBase<ThreadSafeRingLogger>
	{
		/*
			# Thread-Safe Ring File Logger (interface)

			## About
			@placeholder

			## Notes
			@placeholder
		*/

		/* Elements */
		mutable std::mutex filepathMutex;

		/* Methods */

		// Constructors & Destructor
		ThreadSafeRingFileLogger(const std::string& _filepath = "", const uint32_t _size = 64, const uint8_t _level = LoggingLevel::LOG_LEVEL_INTERNAL) : FileLoggerBase<ThreadSafeRingLogger>(_filepath, _size, _level)
		{};
		ThreadSafeRingFileLogger(const ThreadSafeRingFileLogger& _src) : FileLoggerBase<ThreadSafeRingLogger>(_src)
		{};
		ThreadSafeRingFileLogger(ThreadSafeRingFileLogger&& _src) : FileLoggerBase<ThreadSafeRingLogger>(std::move(_src))
		{};
		virtual ~ThreadSafeRingFileLogger()
		{};

		// Mutex Methods
		inline std::mutex& getFilepathMutex()
		{
			return filepathMutex;
		};

		// Filepath Methods
		inline void setFilepath(const std::string& _filepath) override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			this->filepath = _filepath;
		};
		inline void setFilepath(std::string&& _filepath) override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			this->filepath = std::move(_filepath);
		};
		inline std::string getFilepath() const override
		{
			std::lock_guard<std::mutex> lock(this->filepathMutex);
			return this->filepath;
		};

		// File Writing Methods
		inline virtual int8_t _lockFreeWriteToFile(const bool _flushAfterWriting = true)
		{
			// Check if the file exists.
			const bool _append = fileExists(this->filepath);

			// Populate the data string.
			std::string data = this->logger.toCSV(!_append);

			// Write to disk.
			if (file::write(this->filepath, data, _append) != 0)
			{
				return -1;
			};

			// Flush the container.
			if (_flushAfterWriting)
			{
				this->logger.clear();
			};

			// Success!
			return 0;
		};
		inline virtual int8_t writeToFile(const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// Perform the write.
			return _lockFreeWriteToFile(_flushAfterWriting);
		};

		inline virtual int8_t writeToFile(const char* _filepath, const bool _flushAfterWriting = true) override
		{
			return FileLoggerBase<ThreadSafeRingLogger>::writeToFile(_filepath, _flushAfterWriting);
		};
		inline virtual int8_t writeToFile(const std::string& _filepath, const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->filepath = _filepath;
			};

			// Write and flush.
			if (_lockFreeWriteToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			// Success!
			return 0;
		};
		inline virtual int8_t writeToFile(std::string&& _filepath, const bool _flushAfterWriting = true)
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// If the filepath isn't empty, update this logger's filepath.
			if (!_filepath.empty())
			{
				this->filepath = std::move(_filepath);
			};

			// Write and flush.
			if (_lockFreeWriteToFile(_flushAfterWriting) != 0)
			{
				return -1;
			};

			// Success!
			return 0;
		};

		// Internal Logging Methods
		void _logMessage(std::string&& _msg, std::string&& _fn, uint8_t _messageLevel) override
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// Log the messages.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.pushBack(LogMessage(std::move(_msg), std::move(_fn), _messageLevel, get_thread_hash()));
				
				if (this->logger.logs.isFull())
				{
					// @todo - Figure out error handling here. Right now it just continues on.
					this->_lockFreeWriteToFile(true);
				};
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};
		void _logMessage(const std::string& _msg, const std::string& _fn, uint8_t _messageLevel) override
		{
			// Acquire the mutex locks.
			std::lock_guard<std::mutex> logsLock(this->logsMutex);
			std::lock_guard<std::mutex> logLevelLock(this->loggingLevelMutex);
			std::lock_guard<std::mutex> fpLock(this->filepathMutex);

			// Log the messages.
			if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_INTERNAL) != 0)
			{
				this->logger.logs.pushBack(LogMessage(_msg, _fn, _messageLevel, get_thread_hash()));

				if (this->logger.logs.isFull())
				{
					// @todo - Figure out error handling here. Right now it just continues on.
					this->_lockFreeWriteToFile(true);
				};
			}
			else if ((this->logger.loggingLevel & LoggingLevel::LOG_LEVEL_EXPLICIT) != 0)
			{
				std::cout << ("[Message] in " + _fn + "():" + _msg + "[thread " + std::to_string(get_thread_hash()) + "]\n"); // each call to `<<` isn't guaranteed thread-safe.
			};
		};
	};

	// Logging Interface
	struct LoggingInterface
	{
		/*
			# Logging Interface (struct)

			## About
			A class that implements basic logging functions and adds a logger
			pointer. Adding this as a parent to a structure will add logging
			behavior to it automatically.
		*/

		/* Elements */
		Logger* log;

		/* Methods */

		// Constructors & Destructor
		LoggingInterface(Logger* _log = 0) : log(_log)
		{};
		LoggingInterface(const LoggingInterface& src) : log(src.log)
		{};
		virtual ~LoggingInterface()
		{
			this->log = 0;
		};

		// Assignment Operator
		inline LoggingInterface& operator=(const LoggingInterface& B)
		{
			this->log = B.log; // I feel like this might not need a check atm.
			return (*this);
		};

		// Log Methods
		inline void setLog(Logger* log)
		{
			this->log = log;
		};
		inline Logger* getLog() const
		{
			return this->log;
		};

		// Message Logging Methods
		inline void logMessage(std::string&& msg, std::string&& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logMessage(std::move(msg), std::move(fn));
		};
		inline void logMessage(const std::string& msg, const std::string& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logMessage(msg, fn);
		};
		
		// Warning Logging Methods
		inline void logWarning(std::string&& msg, std::string&& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logWarning(std::move(msg), std::move(fn));
		};
		inline void logWarning(const std::string& msg, const std::string& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logWarning(msg, fn);
		};
		
		// Error Logging Methods
		inline void logError(std::string&& msg, std::string&& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logError(std::move(msg), std::move(fn));
		};
		inline void logError(const std::string& msg, const std::string& fn)
		{
			// @note: For speed I didn't ptr check; will crash if log is invalid.
			log->logError(msg, fn);
		};
	};

	/* Type Aliases */
	// @todo

};
#endif