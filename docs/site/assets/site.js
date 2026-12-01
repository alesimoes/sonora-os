(function(){
  var root=document.documentElement,key='sonora-help-theme',b=document.getElementById('theme');
  try{var t=localStorage.getItem(key);if(t)root.setAttribute('data-theme',t)}catch(e){}
  if(b)b.addEventListener('click',function(){
    var dark=root.getAttribute('data-theme')==='dark'||(!root.getAttribute('data-theme')&&matchMedia('(prefers-color-scheme: dark)').matches);
    var next=dark?'light':'dark';root.setAttribute('data-theme',next);try{localStorage.setItem(key,next)}catch(e){}
  });
  var q=document.getElementById('q');
  if(q){
    var cards=[].slice.call(document.querySelectorAll('[data-search]')),fams=[].slice.call(document.querySelectorAll('.family')),none=document.getElementById('none');
    var run=function(){
      var terms=q.value.toLowerCase().split(/\s+/).filter(Boolean),shown=0;
      cards.forEach(function(c){var hay=c.getAttribute('data-search'),ok=terms.every(function(t){return hay.indexOf(t)>=0});c.classList.toggle('hidden',!ok);if(ok)shown++});
      fams.forEach(function(f){f.classList.toggle('hidden',!f.querySelector('.card:not(.hidden)'))});
      none.classList.toggle('hidden',shown>0);
    };
    q.addEventListener('input',run);run();
  }
})();
