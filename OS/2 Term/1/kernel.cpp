#include <intrin.h>
#pragma intrinsic(__inbyte, __outbyte, __outword)

extern "C" unsigned char  __inbyte (unsigned short Port);
extern "C" void            __outbyte(unsigned short Port, unsigned char Data);
extern "C" void            __outword(unsigned short Port, unsigned short Data);
extern "C" int kmain();

typedef unsigned int size_t;

/* ==== tiny CRT ==== */
extern "C" void* memset(void* d,int v,size_t n){unsigned char* p=(unsigned char*)d;for(size_t i=0;i<n;i++)p[i]=(unsigned char)v;return d;}
extern "C" void* memcpy(void* d,const void* s,size_t n){unsigned char* D=(unsigned char*)d;const unsigned char* S=(const unsigned char*)s;for(size_t i=0;i<n;i++)D[i]=S[i];return d;}
extern "C" int memcmp(const void* a,const void* b,size_t n){const unsigned char* A=(const unsigned char*)a;const unsigned char* B=(const unsigned char*)b;for(size_t i=0;i<n;i++){if(A[i]!=B[i])return(int)A[i]-(int)B[i];}return 0;}

/* ==== HW ==== */
#define VIDEO_BUF_PTR 0xB8000
#define VIDEO_WIDTH   80
#define VIDEO_HEIGHT  25
#define CURSOR_PORT   0x3D4
#define KBD_DATA      0x60
#define PIC1_CMD      0x20
#define PIC1_DATA     0x21
#define PIC2_CMD      0xA0
#define PIC2_DATA     0xA1
#define PIT_CMD       0x43
#define PIT_CH0       0x40
#define MAX_CMD_LEN   40

__forceinline unsigned char inb (unsigned short p){ return __inbyte(p); }
__forceinline void          outb(unsigned short p,unsigned char v){ __outbyte(p,v); }
__forceinline void          outw(unsigned short p,unsigned short v){ __outword(p,v); }

/* ==== state ==== */
static unsigned int g_mask=0;                // 26-битная маска из загрузчика (0000:9000)
static volatile unsigned int g_ticks=0;      // тики таймера (IRQ0)
static int  cur_row=0, cur_col=0;
static char input_buf[MAX_CMD_LEN+1]={0};
static int  in_len=0;
static unsigned char is_shiftL=0, is_shiftR=0, is_caps=0;

/* ==== video ==== */
static void cursor_moveto(unsigned int r,unsigned int c){
    unsigned short pos=(unsigned short)(r*VIDEO_WIDTH+c);
    outb(CURSOR_PORT,0x0F); outb(CURSOR_PORT+1,(unsigned char)(pos&0xFF));
    outb(CURSOR_PORT,0x0E); outb(CURSOR_PORT+1,(unsigned char)((pos>>8)&0xFF));
}
static void clear_line(int r){
    unsigned char* v=(unsigned char*)VIDEO_BUF_PTR + r*VIDEO_WIDTH*2;
    for(int i=0;i<VIDEO_WIDTH;i++){ v[i*2]=' '; v[i*2+1]=0x0A; }
}
static void clear_screen(){
    for(int r=0;r<VIDEO_HEIGHT;r++) clear_line(r);
    cur_row=0; cur_col=0; cursor_moveto(0,0);
}
static void scroll_up_one(){
    unsigned char* v=(unsigned char*)VIDEO_BUF_PTR;
    for(int i=0;i<(VIDEO_HEIGHT-1)*VIDEO_WIDTH*2;i++) v[i]=v[i+VIDEO_WIDTH*2];
    clear_line(VIDEO_HEIGHT-1);
    if(cur_row>0) cur_row--;
}
static void newline(){
    cur_col=0;
    if(cur_row==VIDEO_HEIGHT-1) scroll_up_one();
    else cur_row++;
    cursor_moveto(cur_row,cur_col);
}
static void putc_color(char ch,unsigned char color){
    unsigned char* v=(unsigned char*)VIDEO_BUF_PTR + (cur_row*VIDEO_WIDTH + cur_col)*2;
    v[0]=(unsigned char)ch; v[1]=color;
    if(++cur_col>=VIDEO_WIDTH){ cur_col=0; if(cur_row==VIDEO_HEIGHT-1) scroll_up_one(); else cur_row++; }
    cursor_moveto(cur_row,cur_col);
}
static void puts_color(const char* s,unsigned char color){ for(;*s;s++) putc_color(*s,color); }
static void puts_line_color(const char* s,unsigned char color){ puts_color(s,color); newline(); }
static void puts_line(const char* s){ puts_line_color(s,0x0A); }
static void print_prompt(){ putc_color('#',0x0A); putc_color(' ',0x0A); }

/* ==== utils ==== */
static char to_lower(char c){ return (c>='A'&&c<='Z')?(char)(c+32):c; }
static char to_upper(char c){ return (c>='a'&&c<='z')?(char)(c-32):c; }
static int  my_strcmp(const char* a,const char* b){ while(*a && (*a==*b)){a++;b++;} return (int)(unsigned char)(*a)-(int)(unsigned char)(*b); }
static int  strcmp_ci(const char* a,const char* b){ while(*a&&*b){char A=to_lower(*a),B=to_lower(*b); if(A!=B) return (unsigned char)A-(unsigned char)B; ++a; ++b;} return (unsigned char)to_lower(*a)-(unsigned char)to_lower(*b); }
static void my_itoa(int v, char* buf){ int i=0; if(v==0){buf[0]='0';buf[1]=0;return;} int neg=v<0; unsigned int x=neg?-(unsigned int)v:(unsigned int)v; while(x){ buf[i++]=(char)('0'+(x%10)); x/=10; } if(neg) buf[i++]='-'; buf[i]=0; for(int l=0,r=i-1;l<r;l++,r--){char t=buf[l];buf[l]=buf[r];buf[r]=t;} }

/* ==== input helpers ==== */
static void push_char(char c){
    if(in_len>=MAX_CMD_LEN) return;
    unsigned char* v=(unsigned char*)VIDEO_BUF_PTR + (cur_row*VIDEO_WIDTH + cur_col)*2;
    v[0]=(unsigned char)c; v[1]=0x0A;
    input_buf[in_len++]=c; input_buf[in_len]=0;
    if(++cur_col>=VIDEO_WIDTH){ cur_col=0; if(cur_row==VIDEO_HEIGHT-1) scroll_up_one(); else cur_row++; }
    cursor_moveto(cur_row,cur_col);
}
static void pop_char(){
    if(in_len<=0 || cur_col<=2) return; // не стирать "# "
    cur_col--; in_len--; input_buf[in_len]=0;
    unsigned char* v=(unsigned char*)VIDEO_BUF_PTR + (cur_row*VIDEO_WIDTH + cur_col)*2;
    v[0]=' '; v[1]=0x0A; cursor_moveto(cur_row,cur_col);
}

/* ==== banner ==== */
static void print_welcome(){
    cur_row=0; cur_col=0; cursor_moveto(0,0);
    puts_line("Welcome to DictOS! (variant 17, en -> es)");
    puts_line("Commands: help, info, dictinfo, translate <word>, wordstat <letter>, anyword [letter], shutdown");
    char line[96]; int p=0; const char* h="Enabled letters: ";
    for(int i=0;h[i];++i) line[p++]=h[i];
    for(char c='a'; c<='z'; ++c){ line[p++]=((g_mask&(1u<<(c-'a')))?c:'_'); line[p++]=' '; }
    line[p]=0; puts_line(line); puts_line("");
}

/* ==== dictionary (встроенный, >=500 пар, отсортирован) ==== */
struct Pair{ const char* en; const char* es; };
static Pair dict[] = {
/* A */
{"ability","habilidad"},{"able","capaz"},{"about","sobre"},{"above","encima"},{"accept","aceptar"},{"accident","accidente"},{"account","cuenta"},{"across","a trav\202s"},{"act","actuar"},{"action","acci\242n"},{"active","activo"},{"actor","actor"},{"advice","consejo"},{"affect","afectar"},{"afraid","asustado"},{"after","despu\202s"},{"afternoon","tarde"},{"again","otra vez"},{"against","contra"},{"age","edad"},{"agent","agente"},{"agree","acordar"},{"air","aire"},{"airport","aeropuerto"},{"alive","vivo"},{"all","todo"},{"allow","permitir"},{"almost","casi"},{"alone","solo"},{"along","a lo largo"},{"already","ya"},{"also","tambi\202n"},{"always","siempre"},{"amazing","asombroso"},{"among","entre"},{"amount","cantidad"},{"animal","animal"},{"answer","respuesta"},{"anything","cualquier cosa"},{"apartment","apartamento"},{"apple","manzana"},{"area","\240rea"},{"argue","discutir"},{"arm","brazo"},{"arrive","llegar"},{"art","arte"},{"article","art\241culo"},{"artist","artista"},{"ask","preguntar"},{"assume","suponer"},{"at","en"},{"attack","ataque"},{"attempt","intento"},{"attention","atenci\242n"},{"attitude","actitud"},{"autumn","oto\244o"},{"available","disponible"},{"average","promedio"},
/* B */
{"baby","beb\202"},{"back","espalda"},{"bad","malo"},{"bag","bolsa"},{"ball","pelota"},{"bank","banco"},{"base","base"},{"basic","b\240sico"},{"bath","ba\244o"},{"beach","playa"},{"bear","oso"},{"beat","golpear"},{"beautiful","hermoso"},{"because","porque"},{"become","convertirse"},{"bed","cama"},{"before","antes"},{"begin","empezar"},{"behavior","comportamiento"},{"behind","detr\240s"},{"believe","creer"},{"bell","campana"},{"below","debajo"},{"benefit","beneficio"},{"best","mejor"},{"better","mejor"},{"between","entre"},{"bicycle","bicicleta"},{"big","grande"},{"bird","p\240jaro"},{"birth","nacimiento"},{"bit","poco"},{"black","negro"},{"blood","sangre"},{"blue","azul"},{"board","tablero"},{"boat","barco"},{"body","cuerpo"},{"book","libro"},{"boot","bota"},{"border","frontera"},{"bored","aburrido"},{"boring","aburrido"},{"born","nacer"},{"borrow","tomar prestado"},{"both","ambos"},{"bottle","botella"},{"bottom","fondo"},{"box","caja"},{"boy","muchacho"},{"boyfriend","novio"},{"brain","cerebro"},{"bread","pan"},{"break","romper"},{"breakfast","desayuno"},{"breathe","respirar"},{"bridge","puente"},{"bright","brillante"},{"bring","traer"},{"brother","hermano"},{"brown","marr\242n"},{"build","construir"},{"building","edificio"},{"bus","autob\243s"},{"business","negocio"},{"busy","ocupado"},{"but","pero"},{"butter","mantequilla"},{"button","bot\242n"},{"buy","comprar"},
/* C */
{"cake","pastel"},{"call","llamar"},{"camera","c\240mara"},{"camp","campamento"},{"can","poder"},{"candle","vela"},{"candy","caramelo"},{"cap","gorro"},{"capital","capital"},{"car","coche"},{"card","tarjeta"},{"care","cuidar"},{"career","carrera"},{"careful","cuidadoso"},{"carry","llevar"},{"case","caso"},{"cat","gato"},{"catch","atrapar"},{"cause","causa"},{"center","centro"},{"century","siglo"},{"chair","silla"},{"chance","oportunidad"},{"change","cambiar"},{"character","car\240cter"},{"charge","cobrar"},{"cheap","barato"},{"check","comprobar"},{"cheese","queso"},{"chicken","pollo"},{"child","ni\244o"},{"children","ni\244os"},{"choice","elecci\242n"},{"choose","elegir"},{"church","iglesia"},{"city","ciudad"},{"class","clase"},{"clean","limpio"},{"clear","claro"},{"clever","listo"},{"climate","clima"},{"clock","reloj"},{"close","cerrar"},{"cloth","tela"},{"clothes","ropa"},{"cloud","nube"},{"club","club"},{"coat","abrigo"},{"coffee","caf\202"},{"cold","fr\241o"},{"college","colegio"},{"color","color"},{"come","venir"},{"common","com\243n"},{"company","compa\244\241a"},{"compare","comparar"},{"computer","computadora"},{"concert","concierto"},{"condition","condici\242n"},{"confirm","confirmar"},{"connect","conectar"},{"consider","considerar"},{"consist","consistir"},{"contact","contacto"},{"continue","continuar"},{"control","controlar"},{"cook","cocinar"},{"cool","genial"},{"copy","copiar"},{"corner","esquina"},{"correct","correcto"},{"cost","costo"},{"cotton","algod\242n"},{"could","podr\241a"},{"country","pa\241s"},{"course","curso"},{"cover","cubrir"},{"cow","vaca"},{"crash","choque"},{"create","crear"},{"culture","cultura"},{"cup","taza"},{"customer","cliente"},{"cut","cortar"},
/* D */
{"dad","pap\240"},{"daily","diario"},{"dance","bailar"},{"danger","peligro"},{"dark","oscuro"},{"data","datos"},{"date","fecha"},{"daughter","hija"},{"day","d\241a"},{"dead","muerto"},{"deal","acuerdo"},{"dear","querido"},{"death","muerte"},{"decide","decidir"},{"decision","decisi\242n"},{"deep","profundo"},{"defend","defender"},{"degree","grado"},{"deliver","entregar"},{"demand","demanda"},{"department","departamento"},{"depend","depender"},{"describe","describir"},{"desert","desierto"},{"design","dise\244o"},{"desk","escritorio"},{"detail","detalle"},{"develop","desarrollar"},{"device","dispositivo"},{"dialog","di\240logo"},{"dictionary","diccionario"},{"die","morir"},{"different","diferente"},{"difficult","dif\241cil"},{"dinner","cena"},{"direction","direcci\242n"},{"dirty","sucio"},{"discover","descubrir"},{"dish","plato"},{"distance","distancia"},{"do","hacer"},{"doctor","m\202dico"},{"dog","perro"},{"door","puerta"},{"down","abajo"},{"draw","dibujar"},{"dream","sue\244o"},{"dress","vestido"},{"drink","beber"},{"drive","conducir"},{"driver","conductor"},{"drop","soltar"},{"dry","seco"},{"during","durante"},
/* E */
{"each","cada"},{"early","temprano"},{"earth","tierra"},{"east","este"},{"easy","f\240cil"},{"eat","comer"},{"education","educaci\242n"},{"effect","efecto"},{"effort","esfuerzo"},{"egg","huevo"},{"eight","ocho"},{"either","ya sea"},{"elder","mayor"},{"electric","el\202ctrico"},{"else","otro"},{"email","correo"},{"emotion","emoci\242n"},{"empty","vac\241o"},{"end","fin"},{"enemy","enemigo"},{"energy","energ\241a"},{"engine","motor"},{"engineer","ingeniero"},{"enjoy","disfrutar"},{"enough","suficiente"},{"enter","entrar"},{"entire","entero"},{"environment","entorno"},{"equal","igual"},{"error","error"},{"escape","escapar"},{"even","incluso"},{"event","evento"},{"ever","siempre"},{"every","cada"},{"everyone","todos"},{"everything","todo"},{"evidence","evidencia"},{"exact","exacto"},{"example","ejemplo"},{"exercise","ejercicio"},{"experience","experiencia"},{"explain","explicar"},{"eye","ojo"},
/* F */
{"face","cara"},{"fact","hecho"},{"fail","fallar"},{"fall","caer"},{"family","familia"},{"famous","famoso"},{"far","lejos"},{"farm","granja"},{"fast","r\240pido"},{"fat","gordo"},{"father","padre"},{"favorite","favorito"},{"fear","miedo"},{"feed","alimentar"},{"feel","sentir"},{"feeling","sentimiento"},{"few","pocos"},{"field","campo"},{"fight","pelea"},{"figure","figura"},{"file","archivo"},{"fill","llenar"},{"film","pel\241cula"},{"final","final"},{"find","encontrar"},{"fine","bien"},{"finger","dedo"},{"finish","terminar"},{"fire","fuego"},{"first","primero"},{"fish","pez"},{"fit","encajar"},{"five","cinco"},{"flag","bandera"},{"floor","suelo"},{"flower","flor"},{"fly","volar"},{"focus","enfocar"},{"food","comida"},{"foot","pie"},{"football","f\243tbol"},{"for","para"},{"force","fuerza"},{"forest","bosque"},{"forget","olvidar"},{"form","forma"},{"free","libre"},{"friend","amigo"},{"from","de"},{"front","frente"},{"fruit","fruta"},{"full","lleno"},{"fun","diversi\242n"},{"future","futuro"},
/* G */
{"game","juego"},{"garden","jard\241n"},{"gas","gas"},{"general","general"},{"get","obtener"},{"girl","ni\244a"},{"give","dar"},{"glass","vaso"},{"go","ir"},{"goal","meta"},{"good","bueno"},{"goodbye","adi\242s"},{"grandfather","abuelo"},{"grandmother","abuela"},{"grass","hierba"},{"great","genial"},{"green","verde"},{"ground","suelo"},{"group","grupo"},{"grow","crecer"},{"guess","adivinar"},{"gun","arma"},
/* H */
{"hair","cabello"},{"half","mitad"},{"hand","mano"},{"happen","suceder"},{"happy","feliz"},{"hard","dif\241cil"},{"hat","sombrero"},{"have","tener"},{"he","\202l"},{"head","cabeza"},{"health","salud"},{"hear","o\241r"},{"heart","coraz\242n"},{"heat","calor"},{"heavy","pesado"},{"help","ayuda"},{"here","aqu\241"},{"hi","hola"},{"high","alto"},{"hill","colina"},{"history","historia"},{"hit","golpear"},{"hold","sostener"},{"hole","agujero"},{"holiday","vacaciones"},{"home","hogar"},{"hope","esperanza"},{"horse","caballo"},{"hospital","hospital"},{"hot","caliente"},{"hotel","hotel"},{"hour","hora"},{"house","casa"},{"how","c\242mo"},{"however","sin embargo"},{"human","humano"},{"hundred","cien"},{"hungry","hambriento"},
/* I */
{"ice","hielo"},{"idea","idea"},{"if","si"},{"imagine","imaginar"},{"important","importante"},{"improve","mejorar"},{"in","en"},{"include","incluir"},{"income","ingreso"},{"increase","incrementar"},{"indeed","en efecto"},{"industry","industria"},{"information","informaci\242n"},{"inside","adentro"},{"instead","en lugar"},{"instrument","instrumento"},{"interest","inter\202s"},{"international","internacional"},{"interview","entrevista"},{"into","en"},{"introduce","presentar"},{"island","isla"},{"issue","cuesti\242n"},{"it","ello"},{"item","art\241culo"},
/* J */
{"job","trabajo"},{"join","unirse"},{"joke","broma"},{"journey","viaje"},{"joy","alegr\241a"},{"judge","juez"},{"juice","jugo"},{"jump","saltar"},{"junior","junior"},{"just","solo"},
/* K */
{"keep","mantener"},{"key","llave"},{"kid","ni\244o"},{"kill","matar"},{"kind","tipo"},{"king","rey"},{"kitchen","cocina"},{"knee","rodilla"},{"knife","cuchillo"},{"know","saber"},
/* L */
{"lab","laboratorio"},{"lady","se\244ora"},{"land","tierra"},{"language","idioma"},{"large","grande"},{"last","\243ltimo"},{"late","tarde"},{"laugh","re\241r"},{"law","ley"},{"lawyer","abogado"},{"lay","poner"},{"lead","liderar"},{"learn","aprender"},{"least","menos"},{"leave","dejar"},{"left","izquierda"},{"leg","pierna"},{"lesson","lecci\242n"},{"letter","carta"},{"level","nivel"},{"library","biblioteca"},{"lie","mentir"},{"life","vida"},{"light","luz"},{"like","gustar"},{"line","l\241nea"},{"lion","le\242n"},{"lip","labio"},{"list","lista"},{"listen","escuchar"},{"little","peque\244o"},{"live","vivir"},{"local","local"},{"lock","cerradura"},{"long","largo"},{"look","mirar"},{"lose","perder"},{"love","amor"},{"low","bajo"},{"lunch","almuerzo"},
/* M */
{"machine","m\240quina"},{"magazine","revista"},{"mail","correo"},{"main","principal"},{"make","hacer"},{"man","hombre"},{"manage","gestionar"},{"many","muchos"},{"map","mapa"},{"market","mercado"},{"marry","casarse"},{"material","material"},{"matter","asunto"},{"may","poder"},{"maybe","quiz\240s"},{"meal","comida"},{"mean","significar"},{"measure","medir"},{"meat","carne"},{"media","medios"},{"medical","m\202dico"},{"meet","conocer"},{"memory","memoria"},{"mention","mencionar"},{"message","mensaje"},{"metal","metal"},{"method","m\202todo"},{"middle","medio"},{"milk","leche"},{"million","mill\242n"},{"mind","mente"},{"minute","minuto"},{"miss","perder"},{"mistake","error"},{"mobile","m\242vil"},{"modern","moderno"},{"moment","momento"},{"money","dinero"},{"monkey","mono"},{"month","mes"},{"moon","luna"},{"morning","ma\244ana"},{"mother","madre"},{"mountain","monta\244a"},{"mouse","rat\242n"},{"mouth","boca"},{"move","mover"},{"movie","pel\241cula"},{"much","mucho"},{"music","m\243sica"},{"must","deber"},{"my","mi"},
/* N */
{"name","nombre"},{"nation","naci\242n"},{"natural","natural"},{"nature","naturaleza"},{"near","cerca"},{"nearly","casi"},{"neck","cuello"},{"need","necesitar"},{"neighbor","vecino"},{"neither","ninguno"},{"nest","nido"},{"never","nunca"},{"new","nuevo"},{"news","noticias"},{"next","siguiente"},{"nice","agradable"},{"night","noche"},{"nine","nueve"},{"no","no"},{"noise","ruido"},{"normal","normal"},{"north","norte"},{"nose","nariz"},{"not","no"},{"note","nota"},{"nothing","nada"},{"notice","aviso"},{"now","ahora"},{"number","n\243mero"},{"nurse","enfermera"},
/* O */
{"object","objeto"},{"ocean","oc\202ano"},{"of","de"},{"off","apagado"},{"offer","ofrecer"},{"office","oficina"},{"often","a menudo"},{"oil","aceite"},{"old","viejo"},{"on","en"},{"once","una vez"},{"one","uno"},{"only","s\242lo"},{"open","abrir"},{"opinion","opini\242n"},{"opportunity","oportunidad"},{"or","o"},{"orange","naranja"},{"order","orden"},{"other","otro"},{"our","nuestro"},{"out","fuera"},{"outside","afuera"},{"over","sobre"},{"own","propio"},
/* P */
{"pack","empaquetar"},{"page","p\240gina"},{"pain","dolor"},{"paint","pintar"},{"pair","par"},{"paper","papel"},{"parent","padre"},{"park","parque"},{"part","parte"},{"party","fiesta"},{"pass","pasar"},{"passenger","pasajero"},{"past","pasado"},{"path","sendero"},{"pay","pagar"},{"peace","paz"},{"pen","bol\241grafo"},{"people","gente"},{"percent","por ciento"},{"perfect","perfecto"},{"period","per\241odo"},{"person","persona"},{"pet","mascota"},{"phone","tel\202fono"},{"photo","foto"},{"phrase","frase"},{"pick","elegir"},{"picture","imagen"},{"piece","pieza"},{"pig","cerdo"},{"place","lugar"},{"plan","plan"},{"plane","avi\242n"},{"plant","planta"},{"plastic","pl\240stico"},{"plate","plato"},{"play","jugar"},{"player","jugador"},{"please","por favor"},{"pleasure","placer"},{"plenty","mucho"},{"pocket","bolsillo"},{"point","punto"},{"police","polic\241a"},{"policy","pol\241tica"},{"politics","pol\241tica"},{"poor","pobre"},{"popular","popular"},{"position","posici\242n"},{"possible","posible"},{"post","correo"},{"potato","patata"},{"power","poder"},{"practice","pr\240ctica"},{"prepare","preparar"},{"present","presente"},{"president","presidente"},{"press","presionar"},{"pretty","bonito"},{"price","precio"},{"print","imprimir"},{"problem","problema"},{"produce","producir"},{"product","producto"},{"program","programa"},{"project","proyecto"},{"promise","prometer"},{"property","propiedad"},{"protect","proteger"},{"prove","probar"},{"public","p\243blico"},{"pull","tirar"},{"push","empujar"},{"put","poner"},
/* Q */
{"quality","calidad"},{"quarter","cuarto"},{"question","pregunta"},{"quick","r\240pido"},{"quiet","silencioso"},{"quite","bastante"},
/* R */
{"rabbit","conejo"},{"rain","lluvia"},{"raise","elevar"},{"range","rango"},{"rare","raro"},{"rate","tasa"},{"rather","m\240s bien"},{"reach","alcanzar"},{"read","leer"},{"ready","listo"},{"real","real"},{"realize","darse cuenta"},{"reason","raz\242n"},{"receive","recibir"},{"recent","reciente"},{"record","registro"},{"red","rojo"},{"reduce","reducir"},{"refer","referir"},{"reflect","reflejar"},{"region","regi\242n"},{"relationship","relaci\242n"},{"religion","religi\242n"},{"remain","permanecer"},{"remember","recordar"},{"remove","eliminar"},{"repeat","repetir"},{"replace","reemplazar"},{"report","informe"},{"represent","representar"},{"require","requerir"},{"research","investigaci\242n"},{"respect","respeto"},{"respond","responder"},{"result","resultado"},{"restaurant","restaurante"},{"return","volver"},{"reveal","revelar"},{"rich","rico"},{"ride","montar"},{"right","derecha"},{"ring","anillo"},{"rise","subir"},{"river","r\241o"},{"road","carretera"},{"rock","roca"},{"room","habitaci\242n"},{"root","ra\241z"},{"rope","cuerda"},{"rough","\240spero"},{"round","redondo"},{"rule","regla"},{"run","correr"},
/* S */
{"safe","seguro"},{"salt","sal"},{"same","mismo"},{"sand","arena"},{"save","guardar"},{"say","decir"},{"school","escuela"},{"science","ciencia"},{"sea","mar"},{"season","estaci\242n"},{"seat","asiento"},{"second","segundo"},{"secret","secreto"},{"see","ver"},{"seem","parecer"},{"self","uno mismo"},{"sell","vender"},{"send","enviar"},{"sense","sentido"},{"sentence","oraci\242n"},{"separate","separar"},{"serious","serio"},{"service","servicio"},{"seven","siete"},{"several","varios"},{"sex","sexo"},{"shade","sombra"},{"shake","sacudir"},{"shape","forma"},{"share","compartir"},{"sharp","afilado"},{"she","ella"},{"sheet","hoja"},{"shelf","estante"},{"ship","barco"},{"shirt","camisa"},{"shoe","zapato"},{"shoot","disparar"},{"shop","tienda"},{"short","corto"},{"should","deber\241a"},{"shoulder","hombro"},{"shout","gritar"},{"show","mostrar"},{"shut","cerrar"},{"sick","enfermo"},{"side","lado"},{"sign","se\244al"},{"simple","simple"},{"since","desde"},{"sing","cantar"},{"single","soltero"},{"sister","hermana"},{"sit","sentarse"},{"site","sitio"},{"six","seis"},{"size","tama\244o"},{"skill","habilidad"},{"skin","piel"},{"sky","cielo"},{"sleep","dormir"},{"small","peque\244o"},{"smell","olor"},{"smile","sonre\241r"},{"snow","nieve"},{"so","as\241"},{"soap","jab\242n"},{"social","social"},{"society","sociedad"},{"sock","calcet\241n"},{"soft","suave"},{"soldier","soldado"},{"solution","soluci\242n"},{"some","alguno"},{"someone","alguien"},{"something","algo"},{"sometimes","a veces"},{"somewhere","alg\243n lugar"},{"son","hijo"},{"song","canci\242n"},{"soon","pronto"},{"sorry","lo siento"},{"sound","sonido"},{"soup","sopa"},{"south","sur"},{"space","espacio"},{"speak","hablar"},{"special","especial"},{"speech","discurso"},{"speed","velocidad"},{"spell","deletrear"},{"spend","gastar"},{"spirit","esp\241ritu"},{"sport","deporte"},{"spring","primavera"},{"square","cuadrado"},{"stand","estar de pie"},{"star","estrella"},{"start","empezar"},{"station","estaci\242n"},{"stay","quedarse"},{"steal","robar"},{"step","paso"},{"stick","palo"},{"still","todav\241a"},{"stone","piedra"},{"stop","parar"},{"store","tienda"},{"storm","tormenta"},{"story","historia"},{"strange","extra\244o"},{"street","calle"},{"strong","fuerte"},{"student","estudiante"},{"study","estudiar"},{"stuff","cosas"},{"stupid","est\241pido"},{"style","estilo"},{"subject","asignatura"},{"success","\202xito"},{"such","tal"},{"sudden","repentino"},{"sugar","az\243car"},{"summer","verano"},{"sun","sol"},{"support","apoyo"},{"sure","seguro"},{"surprise","sorpresa"},{"swim","nadar"},{"system","sistema"},
/* T */
{"table","mesa"},{"take","tomar"},{"talk","hablar"},{"tall","alto"},{"tea","t\202"},{"teach","ense\244ar"},{"teacher","maestro"},{"team","equipo"},{"tear","rasgar"},{"technology","tecnolog\241a"},{"telephone","tel\202fono"},{"television","televisi\242n"},{"tell","decir"},{"temperature","temperatura"},{"ten","diez"},{"term","t\202rmino"},{"test","prueba"},{"than","que"},{"thank","agradecer"},{"that","ese"},{"the","el"},{"their","su"},{"them","ellos"},{"then","entonces"},{"there","all\241"},{"these","estos"},{"they","ellos"},{"thick","grueso"},{"thin","delgado"},{"thing","cosa"},{"think","pensar"},{"third","tercero"},{"this","este"},{"those","esos"},{"though","aunque"},{"thought","pensamiento"},{"thousand","mil"},{"three","tres"},{"through","a trav\202s"},{"throw","lanzar"},{"ticket","boleto"},{"time","tiempo"},{"tired","cansado"},{"to","a"},{"today","hoy"},{"together","juntos"},{"tomorrow","ma\244ana"},{"tonight","esta noche"},{"too","tambien"},{"tool","herramienta"},{"tooth","diente"},{"top","cima"},{"total","total"},{"touch","tocar"},{"town","pueblo"},{"train","tren"},{"travel","viajar"},{"tree","\240rbol"},{"trouble","problema"},{"true","verdadero"},{"try","intentar"},{"turn","girar"},{"twice","dos veces"},{"type","tipo"},
/* U */
{"ugly","feo"},{"uncle","t\241o"},{"under","debajo"},{"understand","entender"},{"unit","unidad"},{"university","universidad"},{"until","hasta"},{"up","arriba"},{"use","usar"},{"useful","\243til"},{"usual","usual"},
/* V */
{"vacation","vacaciones"},{"valley","valle"},{"value","valor"},{"various","varios"},{"vegetable","verdura"},{"very","muy"},{"victim","v\241ctima"},{"victory","victoria"},{"village","pueblo"},{"visit","visitar"},{"voice","voz"},{"volcano","volc\240n"},{"vote","votar"},
/* W */
{"wait","esperar"},{"wake","despertar"},{"walk","caminar"},{"wall","pared"},{"want","querer"},{"warm","c\240lido"},{"warn","advertir"},{"wash","lavar"},{"watch","mirar"},{"water","agua"},{"way","camino"},{"we","nosotros"},{"weak","d\202bil"},{"wear","llevar"},{"weather","clima"},{"web","web"},{"wedding","boda"},{"week","semana"},{"weekend","fin de semana"},{"weight","peso"},{"welcome","bienvenido"},{"well","bien"},{"west","oeste"},{"wet","mojado"},{"what","\241qu\202?"},{"wheel","rueda"},{"when","cu\240ndo"},{"where","d\242nde"},{"which","cu\240l"},{"while","mientras"},{"white","blanco"},{"who","qui\202n"},{"whole","entero"},{"why","por qu\202"},{"wide","ancho"},{"wife","esposa"},{"wild","salvaje"},{"will","voluntad"},{"win","ganar"},{"wind","viento"},{"window","ventana"},{"wine","vino"},{"winter","invierno"},{"wire","cable"},{"wish","desear"},{"with","con"},{"within","dentro"},{"without","sin"},{"woman","mujer"},{"wonder","maravilla"},{"wood","madera"},{"word","palabra"},{"work","trabajo"},{"world","mundo"},{"worry","preocuparse"},{"write","escribir"},{"wrong","incorrecto"},
/* X */
{"x-ray","radiograf\241a"},
/* Y */
{"yard","patio"},{"year","a\244o"},{"yellow","amarillo"},{"yes","s\241"},{"yesterday","ayer"},{"yet","a\243n"},{"you","t\243"},{"young","joven"},{"your","tu"},{"yourself","t\243 mismo"},
/* Z */
{"zebra","cebra"},{"zero","cero"},{"zone","zona"},{"zoo","zool\242gico"}
};
static const int DICT_N=sizeof(dict)/sizeof(dict[0]);

/* ==== dict utils ==== */
static int  bsearch_en(const char* key){ int L=0,R=DICT_N-1; while(L<=R){ int M=(L+R)>>1; int c=strcmp_ci(key,dict[M].en); if(c==0) return M; if(c<0) R=M-1; else L=M+1; } return -1; }
static int  lower_bound_letter(char c){ int lo=0,hi=DICT_N; while(lo<hi){ int m=(lo+hi)>>1; char fc=to_lower(dict[m].en[0]); if(fc<c) lo=m+1; else hi=m; } return lo; }
static int  upper_bound_letter(char c){ int lo=0,hi=DICT_N; while(lo<hi){ int m=(lo+hi)>>1; char fc=to_lower(dict[m].en[0]); if(fc<=c) lo=m+1; else hi=m; } return lo; }
static int  letter_allowed(char c){ c=to_lower(c); if(c<'a'||c>'z') return 0; return (g_mask & (1u<<(c-'a'))) != 0; }

/* ==== commands ==== */
static void cmd_help(){ puts_line("help | info | dictinfo | translate <word> | wordstat <letter> | anyword [letter] | shutdown"); }
static void cmd_info(){
    puts_line("DictOS: English -> Spanish.");
    puts_line("Author: Terentev Artem.");
    puts_line("Assembler: YASM (Intel). Compiler: MSVC.");
    char buf[96]; int p=0; const char* h="Enabled letters: ";
    for(int i=0;h[i];++i) buf[p++]=h[i];
    for(char c='a';c<='z';++c){ buf[p++]= (letter_allowed(c)?c:'_'); buf[p++]=' '; }
    buf[p]=0; puts_line(buf);
}
static void cmd_dictinfo(){
    puts_line("Dictionary: en -> es");
    char num[16], line[64];
    my_itoa(DICT_N,num); int p=0; const char*s1="Number of words: ";
    for(int i=0;s1[i];++i) line[p++]=s1[i]; for(int i=0;num[i];++i) line[p++]=num[i]; line[p]=0; puts_line(line);
    int loaded=0; for(int i=0;i<DICT_N;++i) if(letter_allowed(dict[i].en[0])) ++loaded;
    my_itoa(loaded,num); p=0; const char*s2="Number of loaded words: ";
    for(int i=0;s2[i];++i) line[p++]=s2[i]; for(int i=0;num[i];++i) line[p++]=num[i]; line[p]=0; puts_line(line);
}
static void cmd_translate(const char* w){
    if(!w||!w[0]){ puts_line_color("Error: empty word",0x0C); return; }
    if(!letter_allowed(w[0])){ puts_line_color("Error: word not loaded",0x0C); return; }
    int idx=bsearch_en(w); if(idx<0){ puts_line_color("Error: A word is unknown",0x0C); return; }
    puts_line(dict[idx].es);
}
static void cmd_wordstat(char l){
    char c=to_lower(l); if(c<'a'||c>'z'){ puts_line_color("Error: invalid letter",0x0C); return; }
    int cnt=0; if(letter_allowed(c)) for(int i=0;i<DICT_N;i++) if(to_lower(dict[i].en[0])==c) cnt++;
    char num[16]; my_itoa(cnt,num);
    char line[64]="Letter '"; int L=8; line[L++]=c; const char*t="': "; for(int i=0;t[i];i++) line[L++]=t[i]; for(int i=0;num[i];i++) line[L++]=num[i];
    const char* tail=(cnt==1)?" word loaded.":" words loaded."; for(int i=0;tail[i];i++) line[L++]=tail[i]; line[L]=0; puts_line(line);
}

/* anyword [letter] */
static unsigned int rng_state=1;
static unsigned int rand_(){ rng_state = rng_state*1664525u + 1013904223u; return rng_state; }
static void cmd_anyword(const char* arg){
    int L=0,R=DICT_N-1;
    if(arg && arg[0]){
        char c=to_lower(arg[0]);
        if(c<'a'||c>'z'){ puts_line_color("Error: invalid letter",0x0C); return; }
        if(!letter_allowed(c)){ puts_line_color("Error: no words",0x0C); return; }
        int lb=lower_bound_letter(c), ub=upper_bound_letter(c);
        if(lb>=ub){ puts_line_color("Error: no words",0x0C); return; }
        L=lb; R=ub-1;
    }
    if(R<L){ puts_line_color("Error: no words",0x0C); return; }
    unsigned int span=(unsigned int)(R-L+1);
    unsigned int k= rand_()%span + (unsigned int)L;
    char out[128]; int p=0;
    const char* a=dict[k].en; const char* b=dict[k].es;
    while(*a) out[p++]=*a++;
    out[p++]=':'; out[p++]=' ';
    while(*b) out[p++]=*b++;
    out[p]=0; puts_line(out);
}

/* parse/exec */
static void execute_line(){
    int i=0; while(i<in_len && input_buf[i]==' ') ++i;
    char cmd[48]={0}; int j=0;
    while(i<in_len && input_buf[i]!=' ' && j<47){ char c=input_buf[i++]; if(c>='A'&&c<='Z') c=(char)(c+32); cmd[j++]=c; }
    while(i<in_len && input_buf[i]==' ') ++i;
    char arg[64]={0}; j=0;
    while(i<in_len && j<63){ char c=input_buf[i++]; arg[j++]=c; } arg[j]=0;

    if(!cmd[0]) return;
    if(!my_strcmp(cmd,"help")){cmd_help();return;}
    if(!my_strcmp(cmd,"info")){cmd_info();return;}
    if(!my_strcmp(cmd,"dictinfo")){cmd_dictinfo();return;}
    if(!my_strcmp(cmd,"translate")){cmd_translate(arg);return;}
    if(!my_strcmp(cmd,"wordstat")){cmd_wordstat(arg[0]);return;}
    if(!my_strcmp(cmd,"anyword")){cmd_anyword(arg);return;}
    if(!my_strcmp(cmd,"shutdown")){outw(0x604,0x2000);return;}
    puts_line_color("Error: command not recognized",0x0C);
}

/* ==== IDT/IRQ ==== */
#pragma pack(push,1)
struct idt_entry{ unsigned short off_lo, sel; unsigned char zero, flags; unsigned short off_hi; };
struct idt_ptr  { unsigned short limit; unsigned int base; };
#pragma pack(pop)

static idt_entry g_idt[256]; static idt_ptr g_idtp;
typedef void (*intr_handler)();

static void intr_reg(int num,unsigned short sel,unsigned char flags,intr_handler h){
    unsigned int a=(unsigned int)h;
    g_idt[num].off_lo=(unsigned short)(a&0xFFFF);
    g_idt[num].sel=sel; g_idt[num].zero=0; g_idt[num].flags=flags;
    g_idt[num].off_hi=(unsigned short)(a>>16);
}
__declspec(naked) void default_intr(){ __asm { pusha } __asm { popa } __asm { iretd } }

/* IRQ0: timer */
__declspec(naked) void irq0_handler(){
    __asm { pusha }
    g_ticks++;
    outb(PIC1_CMD,0x20);                // EOI master
    __asm { popa }
    __asm { iretd }
}

/* клавиатура: сканкоды */
static void on_scancode(unsigned char sc){
    if(sc==0x2A){ is_shiftL=1; return; }   // LShift make
    if(sc==0x36){ is_shiftR=1; return; }   // RShift make
    if(sc==0xAA){ is_shiftL=0; return; }   // LShift break
    if(sc==0xB6){ is_shiftR=0; return; }   // RShift break
    if(sc==0x3A){ is_caps=(unsigned char)!is_caps; return; } // CapsLock toggle

    if(sc==0x0E){ pop_char(); return; }      // Backspace
    if(sc==0x39){ push_char(' '); return; }  // Space
    if(sc==0x1C){
        newline();
        input_buf[in_len]=0;
        execute_line();
        in_len=0; input_buf[0]=0;
        print_prompt();
        return;
    }

    char c=0;
    if(sc >= 16 && sc <= 25) c = "qwertyuiop"[sc - 16];
    else if(sc >= 30 && sc <= 38) c = "asdfghjkl"[sc - 30];
    else if(sc >= 44 && sc <= 50) c = "zxcvbnm"[sc - 44];
    else if(sc >= 2 && sc <= 11){ const char* nums="1234567890"; c=nums[sc-2]; }
    else if(sc==12) c='-'; else if(sc==13) c='=';
    else if(sc==53) c='/'; // main '/'
    else if(sc==55) c='*'; // numpad
    else if(sc==74) c='-'; // numpad
    else if(sc==78) c='+'; // numpad

    if(!c) return;

    int shift=(is_shiftL||is_shiftR);
    if((c>='a'&&c<='z')||(c>='A'&&c<='Z')){
        int want_upper = (shift ^ (is_caps?1:0));
        c = want_upper? to_upper(c) : to_lower(c);
    }else if(shift){
        switch(c){
            case '1': c='!'; break; case '2': c='@'; break; case '3': c='#'; break;
            case '4': c='$'; break; case '5': c='%'; break; case '6': c='^'; break;
            case '7': c='&'; break; case '8': c='*'; break; case '9': c='('; break;
            case '0': c=')'; break; case '-': c='_'; break; case '=': c='+'; break;
            case '/': c='?'; break;
        }
    }

    if((c>=32 && c<=126) && in_len<MAX_CMD_LEN) push_char(c);
}

/* IRQ1: naked без локальных переменных */
__declspec(naked) void keyb_handler(){
    __asm {
        pusha
        in   al, 0x60          ; read scancode
        movzx eax, al
        push eax
        call on_scancode
        add  esp, 4
        mov  al, 0x20
        out  0x20, al          ; EOI master
        popa
        iretd
    }
}

/* ==== PIC & PIT ==== */
static void pic_remap(){
    outb(PIC1_CMD,0x11); outb(PIC2_CMD,0x11);
    outb(PIC1_DATA,0x20); outb(PIC2_DATA,0x28);
    outb(PIC1_DATA,0x04); outb(PIC2_DATA,0x02);
    outb(PIC1_DATA,0x01); outb(PIC2_DATA,0x01);
    outb(PIC1_DATA,(unsigned char)~0x03);   // разрешены IRQ0 и IRQ1
    outb(PIC2_DATA,0xFF);
}
static void pit_init_100hz(){
    outb(PIT_CMD,0x36);
    outb(PIT_CH0,(unsigned char)(11932 & 0xFF));
    outb(PIT_CH0,(unsigned char)(11932 >> 8));
}

/* ==== IDT init/load ==== */
#pragma pack(push,1)
struct idt_desc{ unsigned short limit; unsigned int base; };
#pragma pack(pop)
static void idt_init(){
    for(int i=0;i<256;i++) intr_reg(i,0x08,0x8E,default_intr);
    intr_reg(0x20,0x08,0x8E,irq0_handler);
    intr_reg(0x21,0x08,0x8E,keyb_handler);
    g_idtp.base=(unsigned int)&g_idt[0];
    g_idtp.limit=sizeof(g_idt)-1;
    __asm { lidt g_idtp }
}

/* ==== entry ==== */
extern "C" int kmain(){
    __asm { cli }
    g_mask = (*(volatile unsigned int*)0x00009000) & 0x03FFFFFFu;

    // обнулим VGA-курсор и очистим экран
    outb(0x3D4,0x0F); outb(0x3D5,0);
    outb(0x3D4,0x0E); outb(0x3D5,0);
    clear_screen();

    print_welcome();
    print_prompt();

    idt_init();
    pic_remap();
    pit_init_100hz();
    __asm { sti }

    for(;;){ __asm { hlt } }
}
