function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
let d=document.createElement("div"); let a=null; try{a=d.animate([]);}catch(e){}
if(a) miss("Animation",a,["effect","currentTime","startTime","playState","playbackRate","pending","finished","ready","id","replaceState","play","pause","reverse","finish","cancel","persist","commitStyles","updatePlaybackRate","addEventListener","onfinish","oncancel"]); else console.log("NO ANIM");
try{let mq=window.matchMedia("(min-width:1px)"); miss("MediaQueryList",mq,["matches","media","onchange","addEventListener","removeEventListener","addListener","removeListener","dispatchEvent"]);}catch(e){console.log("MQERR "+e);}
try{let io=new IntersectionObserver(()=>{}); miss("IO",io,["root","rootMargin","thresholds","takeRecords","observe","unobserve","disconnect"]);}catch(e){console.log("IOERR "+e);}
try{let ro=new ResizeObserver(()=>{}); miss("RO",ro,["observe","unobserve","disconnect"]);}catch(e){console.log("ROERR "+e);}
try{let mo=new MutationObserver(()=>{}); miss("MO",mo,["observe","disconnect","takeRecords"]);}catch(e){console.log("MOERR "+e);}
try{let po=new PerformanceObserver(()=>{}); miss("PO",po,["observe","disconnect","takeRecords"]);}catch(e){console.log("POERR "+e);}
try{let cs=document.createElement("canvas"); let g=cs.getContext("webgl2"); let sh=null; if(g){sh=g.createShader(g.VERTEX_SHADER);} if(sh) miss("WebGLShader",sh,["type","source","delete","getShaderParameter","getShaderInfoLog","getShaderSource","getShaderPrecisionFormat"]); else console.log("NO SHADER");}catch(e){console.log("GLERR "+e);}
try{let c2=document.createElement("canvas"); let g2=c2.getContext("2d"); miss("CanvasPattern",g2.createPattern(c2,"repeat"),["setTransform"]);}catch(e){console.log("CPERR "+e);}
try{let grad=document.createElement("canvas").getContext("2d").createLinearGradient(0,0,1,1); miss("CanvasGradient",grad,["addColorStop"]);}catch(e){console.log("CGERR "+e);}
try{let st=new CSSStyleDeclaration(); miss("CSSStyleDeclaration",st,["cssText","length","getPropertyValue","getPropertyPriority","setProperty","removeProperty","item","parentRule"]);}catch(e){console.log("CSDERR "+e);}
try{let n=new CSSUnitValue(1,"px"); miss("CSSUnitValue",n,["value","unit","to","toSum","add","sub","mul","div","equals","toJSON","toString"]);}catch(e){console.log("CUVERR "+e);}
