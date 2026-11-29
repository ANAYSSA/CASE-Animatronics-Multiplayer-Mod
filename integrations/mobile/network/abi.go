package main

/*
#include <stdint.h>
#include <stdlib.h>
*/
import "C"

import (
	"encoding/json"
	"sync"
	"sync/atomic"
	"unsafe"
)

var registry sync.Map
var ids atomic.Uint64

//export case_net_new
func case_net_new() C.uint64_t {
	id := ids.Add(1)
	registry.Store(id, newSession())
	return C.uint64_t(id)
}

func output(v any) *C.char {
	b, err := json.Marshal(v)
	if err != nil {
		return C.CString(`{"ok":false,"error":"encoding failure"}`)
	}
	return C.CString(string(b))
}

//export case_net_call
func case_net_call(id C.uint64_t, raw *C.char) *C.char {
	entry, ok := registry.Load(uint64(id))
	if !ok || raw == nil {
		return output(reply{Error: "Invalid session or request"})
	}
	var r request
	if err := json.Unmarshal([]byte(C.GoString(raw)), &r); err != nil {
		return output(reply{Error: "Invalid request JSON"})
	}
	return output(entry.(*session).call(r))
}

//export case_net_next
func case_net_next(id C.uint64_t) *C.char {
	entry, ok := registry.Load(uint64(id))
	if !ok {
		return nil
	}
	e, ok := entry.(*session).next()
	if !ok {
		return nil
	}
	return output(e)
}

//export case_net_free
func case_net_free(p unsafe.Pointer) { C.free(p) }

//export case_net_close
func case_net_close(id C.uint64_t) {
	if e, ok := registry.LoadAndDelete(uint64(id)); ok {
		s := e.(*session)
		s.mu.Lock()
		s.resetLocked()
		s.closed = true
		s.mu.Unlock()
	}
}
func main() {}
