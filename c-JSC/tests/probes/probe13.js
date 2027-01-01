function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
miss("global",globalThis,["structuredClone","queueMicrotask","reportError","atob","btoa","createImageBitmap","setTimeout","clearTimeout","setInterval","requestAnimationFrame","fetch","crypto","performance","indexedDB","caches","navigation","visualViewport","screen","scheduler","trustedTypes","cookieStore","speechSynthesis","documentPictureInPicture","launchQueue","CSS","DOMMatrix","Path2D","ImageData","ImageBitmap","OffscreenCanvas","BroadcastChannel","MessageChannel","MessagePort","Worker","SharedWorker","ServiceWorker","WebSocket","EventSource","XMLHttpRequest","FormData","Headers","Request","Response","AbortController","AbortSignal","Blob","File","FileReader","URL","URLSearchParams","TextEncoder","TextDecoder","ReadableStream","WritableStream","TransformStream","CompressionStream","DecompressionStream","TextEncoderStream","TextDecoderStream","console","Intl","WebAssembly","Atomics","SharedArrayBuffer"]);
miss("URLSearchParams",URLSearchParams.prototype,["append","delete","get","getAll","has","set","sort","forEach","keys","values","entries","size","toString"]);
miss("Headers",Headers.prototype,["append","delete","get","getSetCookie","has","set","forEach","keys","values","entries"]);
miss("AbortSignal",AbortSignal,["abort","timeout","any"]);
miss("AbortSignalP",AbortSignal.prototype,["aborted","reason","onabort","throwIfAborted","addEventListener","removeEventListener"]);
miss("Request",Request.prototype,["clone","arrayBuffer","blob","bytes","formData","json","text","headers","method","url","body","bodyUsed","signal","credentials","mode","referrer","referrerPolicy","redirect","integrity","cache","destination"]);
miss("Response",Response.prototype,["clone","arrayBuffer","blob","bytes","formData","json","text","headers","ok","redirected","status","statusText","type","url","body","bodyUsed"]);
miss("ReadableStream",ReadableStream,["from","of"]);
miss("ReadableStreamP",ReadableStream.prototype,["cancel","getReader","pipeThrough","pipeTo","tee","values","[Symbol.asyncIterator]"]);
miss("WritableStreamP",WritableStream.prototype,["abort","close","getWriter","locked"]);
miss("TransformStreamP",TransformStream.prototype,["readable","writable"]);
miss("console",console,["log","info","warn","error","debug","trace","assert","clear","count","countReset","dir","dirxml","table","time","timeEnd","timeLog","group","groupCollapsed","groupEnd","profile","profileEnd"]);
miss("crypto",crypto,["getRandomValues","randomUUID","subtle"]);
miss("crypto.subtle",crypto.subtle,["digest","encrypt","decrypt","sign","verify","generateKey","deriveKey","deriveBits","importKey","exportKey","wrapKey","unwrapKey"]);
miss("performance",performance,["now","timeOrigin","mark","measure","getEntries","getEntriesByName","getEntriesByType","clearMarks","clearMeasures","clearResourceTimings","toJSON","eventCounts"]);
miss("screen",screen,["width","height","availWidth","availHeight","colorDepth","pixelDepth","orientation"]);
