function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
try{let e=new TextEncoder(); miss("TextEncoder",e,["encoding","encode","encodeInto"]);}catch(x){console.log("TEE "+x);}
try{let d=new TextDecoder("utf-8"); miss("TextDecoder",d,["encoding","fatal","ignoreBOM","decode"]);}catch(x){console.log("TDE "+x);}
try{let es=new EventSource("http://x"); miss("EventSource",es,["url","readyState","withCredentials","onopen","onmessage","onerror","close","addEventListener"]);}catch(x){console.log("ESE "+x);}
try{let bc=new BroadcastChannel("a"); miss("BroadcastChannel",bc,["name","postMessage","close","onmessage","onmessageerror","addEventListener"]);}catch(x){console.log("BCE "+x);}
try{let msg=new MessageChannel(); miss("MessageChannel",msg,["port1","port2"]); miss("MessagePort",msg.port1,["postMessage","start","close","onmessage","onmessageerror","addEventListener","removeEventListener"]);}catch(x){console.log("MCE "+x);}
try{let p=new DOMParser(); miss("DOMParser",p,["parseFromString"]);}catch(x){console.log("DPE "+x);}
try{let xs=new XMLSerializer(); miss("XMLSerializer",xs,["serializeToString"]);}catch(x){console.log("XSE "+x);}
try{let ev=new EventTarget(); miss("EventTarget",ev,["addEventListener","removeEventListener","dispatchEvent"]);}catch(x){console.log("ETE "+x);}
try{let c=new AbortController(); miss("AbortController",c,["signal","abort"]);}catch(x){console.log("ACE "+x);}
try{let u=new URLPattern(); miss("URLPattern",u,["test","exec","protocol","username","password","hostname","port","pathname","search","hash","hasRegExpGroups"]);}catch(x){console.log("UPE "+x);}
try{let ifr=new FileReader(); miss("FileReader",ifr,["readAsArrayBuffer","readAsBinaryString","readAsDataURL","readAsText","abort","readyState","result","error","onloadstart","onprogress","onload","onabort","onerror","onloadend","addEventListener"]);}catch(x){console.log("FRE "+x);}
try{let x=new XMLHttpRequest(); miss("XHR",x,["readyState","status","statusText","response","responseText","responseXML","responseType","responseURL","timeout","withCredentials","upload","onreadystatechange","onload","onerror","onabort","ontimeout","onprogress","onloadstart","onloadend","open","send","abort","setRequestHeader","getResponseHeader","getAllResponseHeaders","overrideMimeType"]);}catch(x){console.log("XHRE "+x);}
