function miss(label,obj,names){ if(obj===undefined||obj===null){console.log("NOOBJ "+label);return;} const m=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)m.push(n);} if(m.length)console.log("MISS "+label+": "+m.join(",")); }
let a=document.createElement("a"); miss("a",a,["href","target","download","rel","relList","hreflang","type","text","referrerPolicy","ping","origin","protocol","host","hostname","port","pathname","search","hash","searchParams","toString"]);
let l=document.createElement("link"); miss("link",l,["href","rel","relList","as","crossOrigin","media","integrity","hreflang","type","sizes","sheet","disabled","fetchPriority","imageSrcset","imageSizes","referrerPolicy"]);
let m=document.createElement("meta"); miss("meta",m,["name","httpEquiv","content","scheme","media"]);
let sc=document.createElement("script"); miss("script",sc,["src","type","async","defer","crossOrigin","text","integrity","noModule","referrerPolicy","fetchPriority","nomodule","supports","blocking"]);
let s=document.createElement("select"); miss("select",s,["name","disabled","multiple","size","options","length","selectedIndex","value","selectedOptions","form","labels","required","add","remove","item","namedItem"]);
let o=document.createElement("option"); miss("option",o,["disabled","form","label","defaultSelected","selected","text","value","index"]);
let t=document.createElement("table"); miss("table",t,["caption","tHead","tFoot","tBodies","rows","createCaption","deleteCaption","createTHead","deleteTHead","createTFoot","deleteTFoot","createTBody","insertRow","deleteRow"]);
let tr=document.createElement("tr"); miss("tr",tr,["cells","rowIndex","sectionRowIndex","insertCell","deleteCell"]);
let td=document.createElement("td"); miss("td",td,["colSpan","rowSpan","headers","cellIndex","abbr","scope"]);
let dl=document.createElement("dialog"); miss("dialog",dl,["open","returnValue","show","showModal","close","cancel","closeWatcher"]);
let det=document.createElement("details"); miss("details",det,["open","name","summary","toggle"]);
let pr=document.createElement("progress"); miss("progress",pr,["value","max","position","labels"]);
let mt=document.createElement("meter"); miss("meter",mt,["value","min","max","low","high","optimum","labels"]);
let fs=document.createElement("fieldset"); miss("fieldset",fs,["disabled","name","elements","type","form","willValidate","validity","validationMessage"]);
let lb=document.createElement("label"); miss("label",lb,["htmlFor","control","form"]);
let ifr=document.createElement("iframe"); miss("iframe",ifr,["src","srcdoc","name","sandbox","allow","allowFullscreen","width","height","referrerPolicy","loading","contentWindow","contentDocument"]);
