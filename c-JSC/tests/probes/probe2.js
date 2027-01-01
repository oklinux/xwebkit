const expect = {
 Node:["nodeType","nodeName","nodeValue","textContent","baseURI","isConnected","ownerDocument","parentNode","parentElement","childNodes","firstChild","lastChild","previousSibling","nextSibling","hasChildNodes","cloneNode","normalize","isEqualNode","isSameNode","compareDocumentPosition","contains","lookupPrefix","isDefaultNamespace","lookupNamespaceURI","insertBefore","appendChild","replaceChild","removeChild"],
 EventTarget:["addEventListener","removeEventListener","dispatchEvent"],
 HTMLElement:["title","lang","dir","hidden","inert","accessKey","draggable","spellcheck","translate","innerText","outerText","contentEditable","isContentEditable","enterKeyHint","inputMode","tabIndex","style","dataset","classList","click","focus","blur","attachInternals","showPopover","hidePopover","togglePopover","popover","offsetParent","offsetTop","offsetLeft","offsetWidth","offsetHeight","offsetWidth"],
 DOMTokenList:["length","value","item","contains","add","remove","toggle","replace","supports","entries","forEach","keys","values"],
 DOMStringMap:["constructor"],
 CSSStyleDeclaration:["cssText","length","item","getPropertyValue","getPropertyPriority","setProperty","removeProperty","parentRule","cssFloat","cssPropertyName","getPropertyValue","setProperty"],
 FormData:["append","delete","get","getAll","has","set","entries","keys","values","forEach"],
 URLSearchParams:["append","delete","get","getAll","has","set","sort","toString","entries","keys","values","forEach","size"],
 FileReader:["readAsArrayBuffer","readAsBinaryString","readAsDataURL","readAsText","abort","readyState","result","error","onload","onerror","onloadend","onprogress","onloadstart","onabort"],
 XMLHttpRequest:["open","setRequestHeader","send","abort","getResponseHeader","getAllResponseHeaders","overrideMimeType","readyState","status","statusText","response","responseText","responseXML","responseURL","responseType","timeout","withCredentials","upload","onreadystatechange","onload","onerror","onprogress","onabort","ontimeout","onloadend","onloadstart"],
 WebSocket:["url","readyState","bufferedAmount","extensions","protocol","binaryType","send","close","onopen","onmessage","onerror","onclose"],
 EventSource:["url","readyState","withCredentials","close","onopen","onmessage","onerror"],
 TextEncoder:["encoding","encode","encodeInto"],
 TextDecoder:["encoding","fatal","ignoreBOM","decode"],
 ReadableStream:["locked","cancel","getReader","pipeThrough","pipeTo","tee","values","[Symbol.asyncIterator]"],
 AbortController:["signal","abort"],
 AbortSignal:["aborted","reason","throwIfAborted","abort","timeout","any"],
 DOMParser:["parseFromString"],
 XMLSerializer:["serializeToString"],
 Range:["startContainer","startOffset","endContainer","endOffset","collapsed","commonAncestorContainer","setStart","setEnd","setStartBefore","setStartAfter","setEndBefore","setEndAfter","collapse","selectNode","selectNodeContents","compareBoundaryPoints","deleteContents","extractContents","cloneContents","insertNode","surroundContents","cloneRange","detach","createContextualFragment","getBoundingClientRect","getClientRects","intersectsNode","isPointInRange","comparePoint","toString"],
 Selection:["anchorNode","anchorOffset","focusNode","focusOffset","isCollapsed","rangeCount","type","getRangeAt","addRange","removeRange","removeAllRanges","empty","collapse","collapseToStart","collapseToEnd","extend","setBaseAndExtent","selectAllChildren","deleteFromDocument","containsNode","toString","modify"],
 Navigation:["currentEntry","canGoBack","canGoForward","navigate","back","forward","traverseTo","updateCurrentEntry","entries","oncurrententrychange","onnavigate","onnavigatesuccess","onnavigateerror"],
 Crypto:["subtle","getRandomValues","randomUUID"],
 SubtleCrypto:["encrypt","decrypt","sign","verify","digest","generateKey","deriveKey","deriveBits","importKey","exportKey","wrapKey","unwrapKey"],
 Storage:["length","key","getItem","setItem","removeItem","clear"],
 Location:["href","origin","protocol","host","hostname","port","pathname","search","hash","assign","reload","replace","toString","ancestorOrigins"],
 History:["length","scrollRestoration","state","back","forward","go","pushState","replaceState"],
 Screen:["width","height","availWidth","availHeight","colorDepth","pixelDepth","orientation","availLeft","availTop","isExtended"],
 Navigator:["userAgent","language","languages","platform","vendor","vendorSub","productSub","appName","appVersion","appCodeName","cookieEnabled","onLine","hardwareConcurrency","deviceMemory","maxTouchPoints","pdfViewerEnabled","webdriver","doNotTrack","clipboard","geolocation","mediaDevices","serviceWorker","connection","storage","credentials","permissions","locks","mediaSession","wakeLock","userAgentData","getBattery","vibrate","share","canShare","sendBeacon","registerProtocolHandler","unregisterProtocolHandler"],
 DOMMatrix:["a","b","c","d","e","f","m11","m12","m13","m14","m21","m22","m23","m24","m31","m32","m33","m34","m41","m42","m43","m44","is2D","isIdentity","multiply","translate","scale","rotate","rotateAxisAngle","skewX","skewY","invert","invertSelf","multiplySelf","translateSelf","scaleSelf","rotateSelf","rotateAxisAngleSelf","skewXSelf","skewYSelf","transformPoint","toFloat32Array","toFloat64Array","toJSON","toString"]
};
function getObj(cls){
  try{
    if (cls==="Node") return document.createElement("div");
    if (cls==="EventTarget") return new EventTarget();
    if (cls==="HTMLElement") return document.createElement("div");
    if (cls==="DOMTokenList") return document.createElement("div").classList;
    if (cls==="DOMStringMap") return document.createElement("div").dataset;
    if (cls==="CSSStyleDeclaration") return document.createElement("div").style;
    if (cls==="FormData") return new FormData();
    if (cls==="URLSearchParams") return new URLSearchParams();
    if (cls==="FileReader") return new FileReader();
    if (cls==="XMLHttpRequest") return new XMLHttpRequest();
    if (cls==="WebSocket") return new WebSocket("ws://127.0.0.1/");
    if (cls==="EventSource") return new EventSource("http://127.0.0.1/");
    if (cls==="TextEncoder") return new TextEncoder();
    if (cls==="TextDecoder") return new TextDecoder();
    if (cls==="ReadableStream") return new ReadableStream();
    if (cls==="AbortController") return new AbortController();
    if (cls==="AbortSignal") return AbortSignal;
    if (cls==="DOMParser") return new DOMParser();
    if (cls==="XMLSerializer") return new XMLSerializer();
    if (cls==="Range") return document.createRange();
    if (cls==="Selection") return window.getSelection();
    if (cls==="Navigation") return window.navigation;
    if (cls==="Crypto") return window.crypto;
    if (cls==="SubtleCrypto") return window.crypto.subtle;
    if (cls==="Storage") return window.localStorage;
    if (cls==="Location") return window.location;
    if (cls==="History") return window.history;
    if (cls==="Screen") return window.screen;
    if (cls==="Navigator") return window.navigator;
    if (cls==="DOMMatrix") return new DOMMatrix();
    return globalThis[cls] && globalThis[cls].prototype;
  }catch(e){ console.log("ERR "+cls+": "+e); return null; }
}
for(const [cls,names] of Object.entries(expect)){
  const obj=getObj(cls); if(!obj){ console.log("NOOBJ "+cls); continue; }
  const miss=[]; for(const n of names){ if(n.startsWith("[")) continue; let v; try{v=obj[n];}catch(e){v=undefined;} if(v===undefined) miss.push(n); }
  if(miss.length) console.log("MISS "+cls+": "+miss.join(","));
}
