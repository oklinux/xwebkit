function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
try{miss("request",new Request("http://x"),["headers","method","url","signal","credentials","mode","referrer","referrerPolicy","redirect","integrity","cache","destination","body","bodyUsed"]);}catch(e){console.log("REQERR "+e);}
try{miss("response",new Response("hi"),["headers","ok","redirected","status","statusText","type","url","body","bodyUsed"]);}catch(e){console.log("RESPERR "+e);}
try{miss("urlsp",new URLSearchParams("a=1"),["append","delete","get","getAll","has","set","sort","forEach","keys","values","entries","size","toString"]);}catch(e){console.log("USPERR "+e);}
try{miss("headers",new Headers(),["append","delete","get","getSetCookie","has","set","forEach","keys","values","entries"]);}catch(e){console.log("HERR "+e);}
try{miss("rs",new ReadableStream(),["cancel","getReader","pipeThrough","pipeTo","tee","values","locked"]);}catch(e){console.log("RSERR "+e);}
try{miss("ws",new WritableStream(),["abort","close","getWriter","locked"]);}catch(e){console.log("WSERR "+e);}
try{miss("ts",new TransformStream(),["readable","writable"]);}catch(e){console.log("TSERR "+e);}
