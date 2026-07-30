/* ═══════════════════════════════════════════════════════════════
   Inferno-as-a-Service — Matrix Canvas Engine & Animation Suite
   ═══════════════════════════════════════════════════════════════ */

let canvas, ctx;
let drops = [];
let animFrameId = null;
let isMatrixActive = true;
let isAudioActive = false;
let activeTerminalTimer = null;

const KATAKANA = 'アカサタナハマヤラワガザダバパイキシチニヒミリヰギジヂビピウクスツヌフムユルグズブヅプエケセテネヘメレヱゲゼデベペオコソトノホモヨロヲゴゾドボポヴッン';
const LATIN = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@#$%&*<>/\\';
const HEX = '0123456789ABCDEF0x';
const CHARS = (KATAKANA + LATIN + HEX).split('');
const FONT_SIZE = 14;

// Audio Synth
let audioCtx = null;

export function playCyberClick() {
  if (!isAudioActive) return;
  try {
    if (!audioCtx) audioCtx = new (window.AudioContext || window.webkitAudioContext)();
    if (audioCtx.state === 'suspended') audioCtx.resume();
    
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    
    osc.type = 'sine';
    osc.frequency.setValueAtTime(800 + Math.random() * 400, audioCtx.currentTime);
    osc.frequency.exponentialRampToValueAtTime(120, audioCtx.currentTime + 0.04);
    
    gain.gain.setValueAtTime(0.08, audioCtx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.001, audioCtx.currentTime + 0.04);
    
    osc.connect(gain);
    gain.connect(audioCtx.destination);
    
    osc.start();
    osc.stop(audioCtx.currentTime + 0.04);
  } catch (e) {
    console.warn("Cyber sound playback failed:", e);
  }
}

export function initMatrixRain() {
  canvas = document.getElementById('matrix-canvas');
  if (!canvas) return;
  
  ctx = canvas.getContext('2d');
  resizeCanvas();
  window.addEventListener('resize', resizeCanvas);
  
  const columns = Math.floor(canvas.width / FONT_SIZE);
  drops = new Array(columns).fill(1).map(() => Math.floor(Math.random() * -100));
  
  if (animFrameId) cancelAnimationFrame(animFrameId);
  drawMatrix();
}

export const initMatrixCanvas = initMatrixRain;

function resizeCanvas() {
  if (!canvas) return;
  canvas.width = window.innerWidth;
  canvas.height = window.innerHeight;
}

function drawMatrix() {
  if (!isMatrixActive || !ctx || !canvas) {
    if (ctx && canvas) ctx.clearRect(0, 0, canvas.width, canvas.height);
    return;
  }
  
  ctx.fillStyle = 'rgba(2, 4, 3, 0.08)';
  ctx.fillRect(0, 0, canvas.width, canvas.height);
  
  ctx.font = `${FONT_SIZE}px "Share Tech Mono", monospace`;
  
  for (let i = 0; i < drops.length; i++) {
    const char = CHARS[Math.floor(Math.random() * CHARS.length)];
    const x = i * FONT_SIZE;
    const y = drops[i] * FONT_SIZE;
    
    if (Math.random() > 0.94) {
      ctx.fillStyle = '#ffffff';
      ctx.shadowColor = '#00ff41';
      ctx.shadowBlur = 10;
    } else if (Math.random() > 0.8) {
      ctx.fillStyle = '#00e5ff';
      ctx.shadowColor = '#00e5ff';
      ctx.shadowBlur = 6;
    } else {
      ctx.fillStyle = '#00ff41';
      ctx.shadowColor = '#00ff41';
      ctx.shadowBlur = 4;
    }
    
    ctx.fillText(char, x, y);
    ctx.shadowBlur = 0;
    
    if (y > canvas.height && Math.random() > 0.975) {
      drops[i] = 0;
    }
    drops[i]++;
  }
  
  animFrameId = requestAnimationFrame(drawMatrix);
}

export function toggleMatrixRain() {
  isMatrixActive = !isMatrixActive;
  const btn = document.getElementById('btn-toggle-matrix');
  if (btn) btn.classList.toggle('active', isMatrixActive);
  
  if (isMatrixActive) {
    drawMatrix();
  } else if (ctx && canvas) {
    ctx.clearRect(0, 0, canvas.width, canvas.height);
  }
}

export function toggleAudio() {
  isAudioActive = !isAudioActive;
  const statusEl = document.querySelector('.sound-status');
  if (statusEl) statusEl.textContent = isAudioActive ? 'ACTIVÉ' : 'DÉSACTIVÉ';
  playCyberClick();
}

export function initVideoLoopEngine() {
  // Clean initialization
}

export const initTypingCanvasEngine = initVideoLoopEngine;

// Scramble Text
export function scrambleText(element, finalText, duration = 1200) {
  if (!element) return;
  const original = finalText;
  const length = original.length;
  let startTime = null;

  function update(timestamp) {
    if (!startTime) startTime = timestamp;
    const progress = Math.min((timestamp - startTime) / duration, 1);
    const revealedLength = Math.floor(progress * length);

    let result = original.substring(0, revealedLength);
    for (let i = revealedLength; i < length; i++) {
      if (original[i] === ' ') {
        result += ' ';
      } else {
        result += CHARS[Math.floor(Math.random() * CHARS.length)];
      }
    }
    element.textContent = result;

    if (progress < 1) {
      requestAnimationFrame(update);
    } else {
      element.textContent = original;
    }
  }

  requestAnimationFrame(update);
}

export function animateSlide(slide) {
  if (!slide) return;
  if (typeof lucide !== 'undefined' && lucide.createIcons) {
    try { lucide.createIcons(); } catch (e) {}
  }

  // Animation de déchiffrement bytecode pour les éléments avec [data-scramble-text]
  const scrambles = slide.querySelectorAll('.bytecode-scramble');
  scrambles.forEach((el, index) => {
    const finalTxt = el.getAttribute('data-scramble-text');
    if (finalTxt) {
      setTimeout(() => {
        scrambleText(el, finalTxt, 1100);
        playCyberClick();
      }, index * 160);
    }
  });

  // Contrôle automatique de la vidéo de la Slide Démo (Lecture unique une seule fois sans boucle)
  const video = slide.querySelector('#demo-video-player');
  if (video) {
    video.currentTime = 0;
    video.removeAttribute('loop');
    video.play().catch(e => console.warn('Demo video play handling:', e));
  }
}

// Controlleur de la Séquence Cinématique à 3 Scènes
export function animateTitleSlide() {
  const slide = document.querySelector('.title-slide');
  if (!slide) return;

  const scene1 = slide.querySelector('#scene-1');
  const scene2 = slide.querySelector('#scene-2');
  const scene3 = slide.querySelector('#scene-3');

  if (!scene1 || !scene2 || !scene3) return;

  // Réinitialiser les compteurs de terminal
  if (activeTerminalTimer) {
    clearInterval(activeTerminalTimer);
    activeTerminalTimer = null;
  }

  // Réinitialiser la Scène 1
  scene1.classList.remove('hidden', 'opacity-0');
  scene1.classList.add('opacity-100');

  scene2.classList.add('hidden', 'opacity-0');
  scene2.classList.remove('opacity-100');

  scene3.classList.add('hidden', 'opacity-0');
  scene3.classList.remove('opacity-100');

  // Scène 1 -> Glitch -> Scène 2 (3.12s)
  setTimeout(() => {
    slide.classList.add('glitch-flash');
    playCyberClick();

    setTimeout(() => {
      slide.classList.remove('glitch-flash');
      scene1.classList.add('opacity-0');
      
      setTimeout(() => {
        scene1.classList.add('hidden');
        scene2.classList.remove('hidden');
        
        setTimeout(() => {
          scene2.classList.remove('opacity-0');
          scene2.classList.add('opacity-100');
          
          // Taper la commande git clone dans la Scène 2
          const typedEl = scene2.querySelector('#typed-cmd-scene2');
          const outputEl = scene2.querySelector('#cmd-output-scene2');
          const command = "git clone https://github.com/sergey-chukhno/inferno_as_a_service";
          
          if (typedEl) typedEl.textContent = '';
          if (outputEl) outputEl.classList.add('hidden');

          let charIdx = 0;
          if (activeTerminalTimer) clearInterval(activeTerminalTimer);
          
          activeTerminalTimer = setInterval(() => {
            if (charIdx < command.length) {
              if (typedEl) typedEl.textContent += command[charIdx];
              playCyberClick();
              charIdx++;
            } else {
              clearInterval(activeTerminalTimer);
              activeTerminalTimer = null;
              
              if (outputEl) {
                outputEl.innerHTML = `Clonage dans 'inferno_as_a_service'...\n<span class="text-primary font-bold">✓ Dépôt cloné. Infrastructure C2 Prête.</span>`;
                outputEl.classList.remove('hidden');
              }

              // Scène 2 -> Glitch -> Scène 3 (Révélation du Titre)
              setTimeout(() => {
                slide.classList.add('glitch-flash');
                playCyberClick();

                setTimeout(() => {
                  slide.classList.remove('glitch-flash');
                  scene2.classList.add('opacity-0');
                  
                  setTimeout(() => {
                    scene2.classList.add('hidden');
                    scene3.classList.remove('hidden');
                    
                    setTimeout(() => {
                      scene3.classList.remove('opacity-0');
                      scene3.classList.add('opacity-100');

                      // Animation Scramble du Titre
                      const heading = scene3.querySelector('#title-heading-scene3');
                      if (heading) {
                        scrambleText(heading, "Inferno-as-a-Service", 1200);
                      }

                      // Animation GSAP pour l'icône du crâne
                      const skullIcon = slide.querySelector('#title-skull-scene3');
                      if (skullIcon && typeof gsap !== 'undefined') {
                        gsap.fromTo(skullIcon,
                          { scale: 0, rotate: -180, opacity: 0 },
                          { scale: 1, rotate: 0, opacity: 1, duration: 0.8, ease: "back.out(1.7)" }
                        );
                      }

                      // Animation 3D Flip GSAP : Les cartes montrent le crâne d'abord (pause 1.5s), puis se retournent sur place
                      const flipCards = scene3.querySelectorAll('.cyber-card-flip');
                      if (flipCards.length > 0 && typeof gsap !== 'undefined') {
                        // Position initiale fixe : Face A (Crâne)
                        gsap.set(flipCards, { rotateY: 0, x: 0, y: 0 });
                        
                        // Rotation 3D séquentielle sur place vers la Face B (Contenu) après 1.5s d'affichage du crâne
                        gsap.to(flipCards, {
                          rotateY: 180,
                          duration: 0.95,
                          stagger: 0.25,
                          delay: 1.5,
                          ease: "power2.out",
                          onStart: function() { playCyberClick(); }
                        });
                      }
                    }, 50);
                  }, 400);
                }, 300);
              }, 2200);
            }
          }, 45);
        }, 50);
      }, 400);
    }, 300);
  }, 3120);
}
