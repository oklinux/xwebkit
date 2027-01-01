function check(label,obj,names){ if(!obj){console.log("NOOBJ "+label);return;} const miss=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)miss.push(n);} if(miss.length)console.log("MISS "+label+": "+miss.join(",")); }
let ss=new CSSStyleSheet(); let idx; try{idx=ss.insertRule(".a{color:red}",0);}catch(e){console.log("ERR insertRule "+e);}
console.log("rules", ss.cssRules.length, "idx", idx);
let rule=ss.cssRules && ss.cssRules[0];
check("CSSStyleRule",rule,["selectorText","style","cssText","type","parentStyleSheet","parentRule","cssRules","insertRule","deleteRule","keyText","keyframeRules","conditionText","media","href","styleSheet","supportsText","name","namespaceURI","prefix"]);
let el=document.createElement("div"); let sr; try{sr=el.attachShadow({mode:"open"});}catch(e){console.log("ERR attachShadow "+e);}
check("ShadowRoot",sr,["mode","delegatesFocus","slotAssignment","host","innerHTML","outerHTML","children","firstElementChild","lastElementChild","childElementCount","querySelector","querySelectorAll","getElementById","activeElement","styleSheets","adoptedStyleSheets","clonable","serializable","fullscreenElement","pictureInPictureElement","pointerLockElement","elementFromPoint"]);
const sv=document.createElement("svg"); check("svg2",sv,["width","height","viewBox","preserveAspectRatio","createSVGPoint","createSVGMatrix","createSVGNumber","createSVGLength","createSVGAngle","getBBox","getCTM"]);
