function check(label,obj,names){ if(!obj){console.log("NOOBJ "+label);return;} const miss=[]; for(const n of names){let v;try{v=obj[n];}catch(e){v=undefined;} if(v===undefined)miss.push(n);} if(miss.length)console.log("MISS "+label+": "+miss.join(",")); }
let f=new File(["abc"],"a.txt",{type:"text/plain",lastModified:1}); check("File",f,["name","lastModified","size","type","webkitRelativePath","text","arrayBuffer","slice","stream","bytes"]);
let dt=new DataTransfer(); check("DataTransfer",dt,["dropEffect","effectAllowed","items","types","files","setData","getData","clearData","setDragImage"]); check("DTIL",dt.items,["length","add","remove","clear"]); let it=dt.items.add("x","text/plain"); check("DTI",it,["kind","type","getAsFile","getAsString","webkitGetAsEntry"]);
let url=new URL("https://example.com:8080/a/b?x=1#h"); check("URL2",url,["origin","protocol","username","password","host","hostname","port","pathname","search","searchParams","hash","href","toString","toJSON"]);
let usp=new URLSearchParams("a=1&b=2"); check("USP",usp,["append","delete","get","getAll","has","set","sort","toString","entries","keys","values","forEach","size"]);
let te=new TextEncoder(); check("TE",te,["encoding","encode","encodeInto"]);
let td=new TextDecoder(); check("TD",td,["encoding","fatal","ignoreBOM","decode"]);
let cs=new CompressionStream("gzip"); check("CS",cs,["readable","writable"]);
let ts=new TransformStream(); check("TS",ts,["readable","writable"]);
let ws=new WritableStream(); check("WS2",ws,["locked","abort","close","getWriter"]);
let wr=ws.getWriter(); check("Writer",wr,["closed","desiredSize","ready","abort","close","releaseLock","write"]);
let rs=new ReadableStream(); let rd=rs.getReader(); check("Reader",rd,["closed","read","cancel","releaseLock"]);
let sab=new SharedArrayBuffer(8); check("SAB",sab,["byteLength","maxByteLength","growable","grow","slice"]);
let ab=new ArrayBuffer(8); check("AB",ab,["byteLength","maxByteLength","resizable","detached","transfer","transferToFixedLength","resize","slice"]);
let dv=new DataView(ab); check("DV",dv,["buffer","byteLength","byteOffset","getInt8","getUint8","getInt16","getUint16","getInt32","getUint32","getFloat32","getFloat64","setInt8","setUint8","setInt16","setUint16","setInt32","setUint32","setFloat32","setFloat64","getBigInt64","setBigInt64"]);
