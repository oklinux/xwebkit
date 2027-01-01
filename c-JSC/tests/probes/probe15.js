function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
try{miss("blob",new Blob(["hi"],{type:"text/plain"}),["size","type","slice","text","arrayBuffer","bytes","stream"]);}catch(e){console.log("BLOBERR "+e);}
try{miss("file",new File(["hi"],"a.txt"),["name","lastModified","size","type","slice","text","arrayBuffer","stream"]);}catch(e){console.log("FILEERR "+e);}
try{miss("formdata",new FormData(),["append","delete","get","getAll","has","set","forEach","keys","values","entries"]);}catch(e){console.log("FDERR "+e);}
try{miss("filereader",new FileReader(),["readAsArrayBuffer","readAsBinaryString","readAsDataURL","readAsText","abort","readyState","result","error","onload","onerror","onloadend","onprogress"]);}catch(e){console.log("FRERR "+e);}
try{miss("imageData",new ImageData(2,2),["width","height","data","colorSpace"]);}catch(e){console.log("IDERR "+e);}
try{miss("offscreen",new OffscreenCanvas(10,10),["width","height","getContext","convertToBlob","transferToImageBitmap"]);}catch(e){console.log("OCERR "+e);}
try{miss("dommatrix",new DOMMatrix(),["a","b","c","d","e","f","m11","m12","m21","m22","m41","m42","is2D","isIdentity","multiply","translate","scale","rotate","inverse","transformPoint","toFloat32Array","toJSON","toString"]);}catch(e){console.log("DMERR "+e);}
try{miss("path2d",new Path2D(),["addPath","closePath","moveTo","lineTo","bezierCurveTo","quadraticCurveTo","arc","arcTo","ellipse","rect","roundRect"]);}catch(e){console.log("P2ERR "+e);}
try{miss("screen",screen,["width","height","availWidth","availHeight","colorDepth","pixelDepth","orientation"]);}catch(e){console.log("SCRERR "+e);}
try{miss("visualViewport",visualViewport,["width","height","offsetLeft","offsetTop","pageLeft","pageTop","scale","addEventListener"]);}catch(e){console.log("VVERR "+e);}
try{miss("navigation",navigation,["navigate","reload","back","forward","traverseTo","entries","currentEntry","canGoBack","canGoForward","onavigate","addEventListener"]);}catch(e){console.log("NAVERR "+e);}
try{miss("indexedDB",indexedDB,["open","deleteDatabase","databases","cmp"]);}catch(e){console.log("IDBERR "+e);}
try{miss("caches",caches,["open","has","delete","keys","match"]);}catch(e){console.log("CACHERR "+e);}
try{miss("CSS",CSS,["escape","registerProperty","supports","highlights","numbered"]);}catch(e){console.log("CSSERR "+e);}
try{miss("trustedTypes",trustedTypes,["createPolicy","getPolicyNames","defaultPolicy"]);}catch(e){console.log("TRUSTERR "+e);}
try{miss("scheduler",scheduler,["postTask","yield","currentTask"]);}catch(e){console.log("SCHEDERR "+e);}
try{miss("cookieStore",cookieStore,["get","getAll","set","delete","onchange","addEventListener"]);}catch(e){console.log("COOKERR "+e);}
try{miss("speechSynthesis",speechSynthesis,["speak","cancel","pause","resume","getVoices","speaking","pending","paused"]);}catch(e){console.log("SPEECHERR "+e);}
