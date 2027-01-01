const expect = {
 CSSStyleDeclaration:["length","item","getPropertyValue","getPropertyPriority","setProperty","removeProperty","parentRule"],
 MediaQueryList:["matches","media","onchange","addListener","removeListener","addEventListener","removeEventListener"],
 MutationObserver:["observe","disconnect","takeRecords"],
 ResizeObserver:["observe","unobserve","disconnect"],
 IntersectionObserver:["observe","unobserve","disconnect","takeRecords","root","rootMargin","thresholds"],
 PerformanceObserver:["observe","disconnect","takeRecords","supportedEntryTypes"],
 ImageData:["width","height","data","colorSpace"],
 ImageBitmap:["width","height","close"],
 OffscreenCanvas:["width","height","getContext","convertToBlob","transferToImageBitmap","addEventListener","removeEventListener"],
 Path2D:["addPath","closePath","moveTo","lineTo","bezierCurveTo","quadraticCurveTo","arc","arcTo","ellipse","rect","roundRect"],
 CanvasGradient:["addColorStop"],
 CanvasPattern:["setTransform"],
 DataTransfer:["dropEffect","effectAllowed","items","types","files","setData","getData","clearData","setDragImage"],
 DataTransferItemList:["length","add","remove","clear"],
 DataTransferItem:["kind","type","getAsFile","getAsString","webkitGetAsEntry"],
 Clipboard:["read","readText","write","writeText"],
 Permissions:["query"],
 PermissionStatus:["state","name","onchange"],
 ServiceWorkerContainer:["controller","ready","register","getRegistration","getRegistrations","startMessages","oncontrollerchange","onmessage","onmessageerror"],
 CacheStorage:["open","has","delete","keys","match"],
 Cache:["match","matchAll","add","addAll","delete","keys","put"],
 IDBFactory:["open","deleteDatabase","databases","cmp"],
 IDBDatabase:["name","version","objectStoreNames","onabort","onclose","onerror","onversionchange","close","createObjectStore","deleteObjectStore","transaction"],
 IDBObjectStore:["name","keyPath","indexNames","transaction","autoIncrement","put","add","delete","clear","get","getKey","getAll","getAllKeys","count","openCursor","openKeyCursor","deleteIndex","createIndex","index"],
 IDBTransaction:["objectStoreNames","mode","durability","db","error","onabort","oncomplete","onerror","abort","objectStore","commit"],
 IDBRequest:["result","error","source","transaction","readyState","onsuccess","onerror","addEventListener","removeEventListener"],
 IDBCursor:["source","direction","key","primaryKey","request","advance","continue","continuePrimaryKey","update","delete"],
 IDBIndex:["name","objectStore","keyPath","unique","multiEntry","get","getKey","getAll","getAllKeys","count","openCursor","openKeyCursor"],
 IDBKeyRange:["lower","upper","lowerOpen","upperOpen","only","lowerBound","upperBound","bound","includes"],
 Crypto:["subtle","getRandomValues","randomUUID"],
 SubtleCrypto:["encrypt","decrypt","sign","verify","digest","generateKey","deriveKey","deriveBits","importKey","exportKey","wrapKey","unwrapKey"],
 Performance:["timeOrigin","now","mark","measure","getEntries","getEntriesByType","getEntriesByName","clearMarks","clearMeasures","clearResourceTimings","setResourceTimingBufferSize","eventCounts","interactionCount","toJSON","onresourcetimingbufferfull"],
 XMLHttpRequest:["open","setRequestHeader","send","abort","getResponseHeader","getAllResponseHeaders","overrideMimeType","readyState","status","statusText","response","responseText","responseXML","responseURL","responseType","timeout","withCredentials","upload","onreadystatechange","onload","onerror","onprogress","onabort","ontimeout","onloadend","onloadstart"],
 Worker:["postMessage","terminate","onmessage","onmessageerror","onerror"],
 WebSocket:["url","readyState","bufferedAmount","extensions","protocol","binaryType","send","close","onopen","onmessage","onerror","onclose"],
 EventSource:["url","readyState","withCredentials","close","onopen","onmessage","onerror"]
};
function getObj(cls){
 try{
  if(cls==="CSSStyleDeclaration") return document.createElement("div").style;
  if(cls==="MediaQueryList") return window.matchMedia("(min-width:0)");
  if(cls==="MutationObserver") return new MutationObserver(function(){});
  if(cls==="ResizeObserver") return new ResizeObserver(function(){});
  if(cls==="IntersectionObserver") return new IntersectionObserver(function(){});
  if(cls==="PerformanceObserver") return new PerformanceObserver(function(){});
  if(cls==="ImageData") return new ImageData(1,1);
  if(cls==="ImageBitmap") return {width:1,height:1,close:function(){}};
  if(cls==="OffscreenCanvas") return new OffscreenCanvas(1,1);
  if(cls==="Path2D") return new Path2D();
  if(cls==="CanvasGradient"){const c=document.createElement("canvas").getContext("2d");return c.createLinearGradient(0,0,1,1);}
  if(cls==="CanvasPattern"){const c=document.createElement("canvas").getContext("2d");return c.createPattern(document.createElement("canvas"),"repeat");}
  if(cls==="DataTransfer") return new DataTransfer();
  if(cls==="DataTransferItemList") return new DataTransfer().items;
  if(cls==="DataTransferItem") return new DataTransfer().items.add("x");
  if(cls==="Clipboard") return navigator.clipboard;
  if(cls==="Permissions") return navigator.permissions;
  if(cls==="PermissionStatus") return {state:"granted",name:"x",onchange:null};
  if(cls==="ServiceWorkerContainer") return navigator.serviceWorker;
  if(cls==="CacheStorage") return caches;
  if(cls==="Cache") return null;
  if(cls==="IDBFactory") return indexedDB;
  if(cls==="IDBDatabase"||cls==="IDBObjectStore"||cls==="IDBTransaction"||cls==="IDBRequest"||cls==="IDBCursor"||cls==="IDBIndex") return null;
  if(cls==="IDBKeyRange") return IDBKeyRange;
  if(cls==="Crypto") return window.crypto;
  if(cls==="SubtleCrypto") return window.crypto.subtle;
  if(cls==="Performance") return performance;
  if(cls==="XMLHttpRequest") return new XMLHttpRequest();
  if(cls==="Worker") return null;
  if(cls==="WebSocket") return null;
  if(cls==="EventSource") return new EventSource("http://127.0.0.1/");
  return globalThis[cls]&&globalThis[cls].prototype;
 }catch(e){console.log("ERR "+cls+": "+e);return null;}
}
for(const [cls,names] of Object.entries(expect)){
 const obj=getObj(cls); if(!obj){console.log("NOOBJ "+cls);continue;}
 const miss=[];for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;}if(v===undefined)miss.push(n);}
 if(miss.length)console.log("MISS "+cls+": "+miss.join(","));
}
