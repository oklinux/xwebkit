function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
let d=document.createElement("div");
miss("div",d,["addEventListener","removeEventListener","dispatchEvent","appendChild","removeChild","replaceChild","insertBefore","contains","compareDocumentPosition","cloneNode","getRootNode","hasChildNodes","isEqualNode","isSameNode","normalize","getElementsByTagName","querySelector","querySelectorAll","matches","closest","getAttribute","setAttribute","removeAttribute","hasAttribute","toggleAttribute","getAttributeNames","getAttributeNode","setAttributeNode","removeAttributeNode","hasAttributes","getElementsByClassName","append","prepend","replaceChildren","replaceWith","remove","before","after","insertAdjacentHTML","insertAdjacentText","insertAdjacentElement","children","childElementCount","firstElementChild","lastElementChild","nextElementSibling","previousElementSibling","parentElement","dataset","style","classList","innerHTML","outerHTML","innerText","textContent","id","className","tagName","localName","namespaceURI","prefix","slot","part","shadowRoot","attachShadow","checkVisibility","animated","getAnimations","animate","computedStyleMap","requestFullscreen","requestPointerLock","scrollIntoView","scrollTo","scrollBy","getBoundingClientRect","getClientRects","getBoxQuads"]);
let c=document.createElement("canvas");
miss("canvas",c,["getContext","toDataURL","toBlob","captureStream","transferControlToOffscreen","width","height","getContextAttributes"]);
let v=document.createElement("video");
miss("video",v,["play","pause","load","canPlayType","addTextTrack","captureStream","fastSeek","playbackRate","currentTime","duration","paused","ended","readyState","videoWidth","videoHeight","srcObject","requestVideoFrameCallback","cancelVideoFrameCallback","getVideoPlaybackQuality","textTracks","audioTracks","videoTracks"]);
let i=document.createElement("input");
miss("input",i,["checkValidity","reportValidity","setCustomValidity","select","setRangeText","setSelectionRange","stepUp","stepDown","selectionStart","selectionEnd","selectionDirection","validity","validationMessage","willValidate","value","defaultValue","checked","indeterminate","files","form","labels","list"]);
let f=document.createElement("form");
miss("form",f,["submit","requestSubmit","reset","checkValidity","reportValidity","elements","length","action","method","enctype","noValidate","acceptCharset","autocomplete"]);
let e=new Event("x");
miss("event",e,["type","target","currentTarget","eventPhase","bubbles","cancelable","composed","defaultPrevented","timeStamp","isTrusted","preventDefault","stopPropagation","stopImmediatePropagation","composedPath","initEvent","srcElement","returnValue","cancelBubble"]);
let ac=new AbortController();
miss("abort",ac,["signal","abort","abort"]);
let sp=document.createElement("span");
miss("shadowcand",sp,["attachShadow","shadowRoot","getHTML","setHTMLUnsafe"]);
let dt=document.createElement("template");
miss("template",dt,["content","cloneNode"]);
