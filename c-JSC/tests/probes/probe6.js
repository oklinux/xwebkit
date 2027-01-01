function check(label,obj,names){ if(!obj){console.log("NOOBJ "+label);return;} const miss=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)miss.push(n);} if(miss.length)console.log("MISS "+label+": "+miss.join(",")); }
let ss; try{ss=new CSSStyleSheet();}catch(e){console.log("ERR CSSStyleSheet: "+e);}
check("CSSStyleSheet",ss,["cssRules","rules","ownerRule","ownerNode","parentStyleSheet","title","type","href","media","disabled","insertRule","deleteRule","addRule","removeRule","replace","replaceSync"]);
let r; try{r=ss.insertRule(".a{color:red}",0);}catch(e){console.log("ERR insertRule: "+e);}
check("CSSStyleRule", r, ["selectorText","style","cssText","type","parentStyleSheet","parentRule","cssRules","insertRule","deleteRule","keyText","keyframeRules","conditionText","media","href","styleSheet","supportsText","name","namespaceURI","prefix"]);
let mql=window.matchMedia("(min-width: 0)"); check("MediaQueryList",mql,["matches","media","onchange","addListener","removeListener","addEventListener","removeEventListener","dispatchEvent"]);
check("Event", new Event("x"), ["type","target","currentTarget","srcElement","eventPhase","bubbles","cancelable","returnValue","cancelBubble","composed","isTrusted","timeStamp","defaultPrevented","preventDefault","stopPropagation","stopImmediatePropagation","composedPath","initEvent"]);
check("CustomEvent", new CustomEvent("x"), ["detail","initCustomEvent"]);
check("MouseEvent", new MouseEvent("x"), ["screenX","screenY","clientX","clientY","pageX","pageY","ctrlKey","shiftKey","altKey","metaKey","button","buttons","relatedTarget","movementX","movementY","getModifierState"]);
check("KeyboardEvent", new KeyboardEvent("x"), ["key","code","location","ctrlKey","shiftKey","altKey","metaKey","repeat","isComposing","charCode","keyCode","which","getModifierState"]);
check("PointerEvent", new PointerEvent("x"), ["pointerId","width","height","pressure","tangentialPressure","tiltX","tiltY","twist","pointerType","isPrimary","getCoalescedEvents","getPredictedEvents"]);
check("TouchEvent", new TouchEvent("x"), ["touches","targetTouches","changedTouches","altKey","metaKey","ctrlKey","shiftKey"]);
check("DragEvent", new DragEvent("x"), ["dataTransfer"]);
check("ProgressEvent", new ProgressEvent("x"), ["lengthComputable","loaded","total"]);
check("ErrorEvent", new ErrorEvent("x"), ["message","filename","lineno","colno","error"]);
check("MessageEvent", new MessageEvent("x"), ["data","origin","lastEventId","source","ports"]);
check("StorageEvent", new StorageEvent("x"), ["key","oldValue","newValue","url","storageArea"]);
check("PromiseRejectionEvent", new PromiseRejectionEvent("x",{}), ["promise","reason"]);
check("Report", new Report("x",[]), ["body","url","type"]);
check("FormData", new FormData(), ["append","delete","get","getAll","has","set","entries","keys","values","forEach"]);
