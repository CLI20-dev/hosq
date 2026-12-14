#let ink = rgb("#212121")
#let soft = rgb("#484848")
#let thin = .4pt + rgb("#929292")
#let small(body,c:soft) = text(size:9.7pt,fill:c,body)
#let edition(id,short,title,body) = {
  set document(title:title,author:"HOSQ",date:none)
  set page(paper:"a4",margin:(x:28mm,top:24mm,bottom:24mm),
    header: [#small[HOSQ  ·  Technical report #id] #h(1fr) #small(emph(short))
      #v(-3pt)#line(length:100%,stroke:thin)],
    footer: [#align(center,context text(size:10pt,counter(page).display()))])
  set text(font:"Libertinus Serif",size:12.4pt,lang:"en",fill:ink)
  set par(leading:.72em,spacing:.91em,justify:true)
  set math.equation(numbering:"(1)")
  show raw: set text(font:"DejaVu Sans Mono",size:.79em,fill:ink)
  show raw.where(block:true): it => block(width:100%,inset:(left:12pt,y:4pt),it)
  show heading.where(level:1): it => block(above:14pt,below:12pt,text(size:18pt,weight:"bold",it.body))
  show heading.where(level:2): it => block(above:14pt,below:6pt,text(size:13pt,weight:"bold",it.body))
  body
}
#let opener(n,title,lead,date:[13 December 2026]) = {
 align(center,[
 #text(size:22pt,weight:"bold",title)
 #v(2pt)
 #small(date)
 ])
 v(4pt)
 block(inset:(x:12pt),text(size:11.2pt)[*Abstract.* #lead])
 v(2pt)
}
#let note(title,body) = block(above:11pt)[#emph(upper(lower(title.text).first())+lower(title.text).slice(1)+".") #body]
#let tab(cols,..items) = {
 set text(size:10.8pt)
 let a = items.pos()
 table(columns:cols,inset:(x:5pt,y:5pt),stroke:none,
  align:if cols.len() >= 4 {(x,y)=>if x==0 {left}else{right}}else{left},
  table.hline(stroke:.65pt+ink),
  ..a.slice(0,cols.len()).map(b=>strong(b)),
  table.hline(stroke:thin),
  ..a.slice(cols.len()),
  table.hline(stroke:.65pt+ink))
}
#let foot(body) = {v(1fr);line(length:27mm,stroke:thin);v(-4pt);block(width:100%,small(body))}
#let next(n,t) = {pagebreak();heading(level:1,[#context counter(page).display() #h(.48em) #t])}
