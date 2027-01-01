function check(label,obj,names){ if(!obj){console.log("NOOBJ "+label);return;} const miss=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)miss.push(n);} if(miss.length)console.log("MISS "+label+": "+miss.join(",")); }
for (const C of ["TextEncoderStream","TextDecoderStream","CompressionStream","DecompressionStream"]) { try { let o=new globalThis[C]("gzip"); check(C,o,["readable","writable","encoding","format"]); } catch(e){ console.log("ERR "+C+": "+e); } }
check("ByteLengthQueuingStrategy", new ByteLengthQueuingStrategy({highWaterMark:1}), ["highWaterMark","size"]);
check("CountQueuingStrategy", new CountQueuingStrategy({highWaterMark:1}), ["highWaterMark","size"]);
check("BroadcastChannel", new BroadcastChannel("x"), ["name","postMessage","close","onmessage","onmessageerror","addEventListener","removeEventListener"]);
check("MessageChannel", new MessageChannel(), ["port1","port2"]);
check("MessagePort", new MessageChannel().port1, ["postMessage","start","close","onmessage","onmessageerror","addEventListener","removeEventListener"]);
check("ImageData2", new ImageData(1,1), ["width","height","data","colorSpace"]);
check("Path2D2", new Path2D(), ["addPath","closePath","moveTo","lineTo","bezierCurveTo","quadraticCurveTo","arc","arcTo","ellipse","rect","roundRect"]);
check("OffscreenCanvas2", new OffscreenCanvas(1,1), ["width","height","getContext","convertToBlob","transferToImageBitmap","addEventListener","removeEventListener"]);
check("URLPattern", new URLPattern({pathname:"/x"}), ["protocol","username","password","hostname","port","pathname","search","hash","baseURL","hasRegExpGroups","test","exec"]);
check("Sanitizer", new Sanitizer(), ["sanitize","sanitizeFor","allowElement","removeElement","replaceElementWithChildren"]);
