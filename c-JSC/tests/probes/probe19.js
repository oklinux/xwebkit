let pc=new RTCPeerConnection(); console.log("pc proto keys:", Object.keys(Object.getPrototypeOf(pc)).join(",")); console.log("pc own:", Object.keys(pc).join(","));
let mr=new MediaRecorder(); console.log("mr proto keys:", Object.keys(Object.getPrototypeOf(mr)).join(","));
console.log("generic keys:",Object.keys(new URLPattern()).join(","));
