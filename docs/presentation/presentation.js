import { animateSlide, animateTitleSlide, initMatrixCanvas, toggleMatrixRain } from './animations.js';

// ═══════════════════════════════════════════════════════════════
// Web Audio Cyber Sound Synthesizer
// ═══════════════════════════════════════════════════════════════
let soundEnabled = false;
let audioCtx = null;

function playCyberClick(freq = 800, type = 'sine', duration = 0.05) {
  if (!soundEnabled) return;
  try {
    if (!audioCtx) audioCtx = new (window.AudioContext || window.webkitAudioContext)();
    if (audioCtx.state === 'suspended') audioCtx.resume();
    
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    osc.type = type;
    osc.frequency.setValueAtTime(freq, audioCtx.currentTime);
    osc.frequency.exponentialRampToValueAtTime(freq / 2, audioCtx.currentTime + duration);
    
    gain.gain.setValueAtTime(0.08, audioCtx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.001, audioCtx.currentTime + duration);
    
    osc.connect(gain);
    gain.connect(audioCtx.destination);
    
    osc.start();
    osc.stop(audioCtx.currentTime + duration);
  } catch (e) {
    console.warn('Audio synth warning:', e);
  }
}

// ═══════════════════════════════════════════════════════════════
// Safe Mermaid Initialization
// ═══════════════════════════════════════════════════════════════
if (typeof mermaid !== 'undefined') {
  try {
    mermaid.initialize({
      startOnLoad: true,
      theme: 'dark',
      maxTextSize: 99999,
      themeVariables: {
        primaryColor: '#00ff41',
        primaryTextColor: '#ffffff',
        primaryBorderColor: 'rgba(0, 255, 65, 0.4)',
        lineColor: '#00ff41',
        secondaryColor: '#060f09',
        tertiaryColor: '#040906',
        mainBkg: '#040906',
        nodeBorder: 'rgba(0, 255, 65, 0.3)',
        clusterBkg: '#020503',
        clusterBorder: 'rgba(0, 255, 65, 0.2)',
        fontFamily: '"Share Tech Mono", monospace',
        fontSize: '11px',
        edgeLabelBackground: '#060f09',
        nodeTextColor: '#ffffff',
        titleColor: '#00ff41',
        actorBorder: 'rgba(0, 255, 65, 0.3)',
        actorBkg: '#060f09',
        signalColor: '#00ff41',
        signalTextColor: '#ffffff',
        labelBoxBkgColor: '#060f09',
        labelBoxBorderColor: 'rgba(0, 255, 65, 0.3)',
        labelTextColor: '#ffffff',
        loopTextColor: '#ffffff',
        activationBorderColor: '#00ff41',
        activationBkgColor: '#060f09',
        sequenceNumberColor: '#00ff41'
      },
      flowchart: { useMaxWidth: true, htmlLabels: true, curve: 'basis', padding: 8 },
      sequence: { useMaxWidth: true, showSequenceNumbers: false, actorFontSize: 11, messageFontSize: 10 },
      pie: { useMaxWidth: true, showData: true, textPosition: 0.5 }
    });
  } catch (e) {
    console.warn('Mermaid init warning:', e);
  }
}

// ═══════════════════════════════════════════════════════════════
// Safe Reveal Initialization & Event Binding
// ═══════════════════════════════════════════════════════════════
function triggerCurrentSlideAnimation() {
  if (typeof Reveal === 'undefined') return;
  try {
    const slide = Reveal.getCurrentSlide();
    if (slide) {
      if (slide.classList.contains('title-slide')) {
        animateTitleSlide(slide);
      } else {
        animateSlide(slide);
      }
    }
  } catch (e) {
    console.warn('Slide animation error:', e);
  }
  if (typeof lucide !== 'undefined' && lucide.createIcons) {
    try { lucide.createIcons(); } catch (e) {}
  }
}

if (typeof Reveal !== 'undefined') {
  try {
    Reveal.initialize({
      hash: true,
      controls: true,
      controlsLayout: 'bottom-right',
      progress: true,
      center: false,
      transition: 'fade',
      backgroundTransition: 'fade',
      width: 1280,
      height: 800,
      margin: 0.03,
      minScale: 0.1,
      maxScale: 2.5,
      plugins: []
    });

    Reveal.on('ready', function() {
      triggerCurrentSlideAnimation();
    });

    Reveal.on('slidechanged', function(event) {
      playCyberClick(900, 'sine', 0.04);
      const slide = event.currentSlide;
      if (slide) {
        if (slide.classList.contains('title-slide')) {
          animateTitleSlide(slide);
        } else {
          animateSlide(slide);
        }
      }
      if (typeof lucide !== 'undefined' && lucide.createIcons) {
        try { lucide.createIcons(); } catch (e) {}
      }
    });
  } catch (e) {
    console.error('Reveal.initialize failed:', e);
  }
}

// ═══════════════════════════════════════════════════════════════
// Setup Toolbar & Keyboard Shortcuts
// ═══════════════════════════════════════════════════════════════
function setupToolbar() {
  const btnMatrix = document.getElementById('btn-toggle-matrix');
  const btnSound = document.getElementById('btn-toggle-sound');
  const btnFullscreen = document.getElementById('btn-toggle-fullscreen');

  if (btnMatrix) {
    btnMatrix.addEventListener('click', () => {
      const state = toggleMatrixRain();
      btnMatrix.classList.toggle('active', state);
      playCyberClick(state ? 1200 : 400, 'triangle', 0.06);
    });
  }

  if (btnSound) {
    btnSound.addEventListener('click', () => {
      soundEnabled = !soundEnabled;
      btnSound.classList.toggle('active', soundEnabled);
      const label = btnSound.querySelector('.sound-status');
      if (label) label.textContent = soundEnabled ? 'ON' : 'OFF';
      if (soundEnabled) playCyberClick(1500, 'sine', 0.1);
    });
  }

  if (btnFullscreen) {
    btnFullscreen.addEventListener('click', () => {
      if (!document.fullscreenElement) {
        document.documentElement.requestFullscreen().catch(() => {});
      } else {
        document.exitFullscreen().catch(() => {});
      }
      playCyberClick(1000, 'square', 0.05);
    });
  }

  window.addEventListener('keydown', (e) => {
    if (e.target && (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA')) return;
    if (e.key === 'm' || e.key === 'M') {
      if (btnMatrix) btnMatrix.click();
    } else if (e.key === 's' || e.key === 'S') {
      if (btnSound) btnSound.click();
    }
  });
}

// Ensure startup on DOMReady / load
function initApp() {
  initMatrixCanvas();
  setupToolbar();
  triggerCurrentSlideAnimation();
}

if (document.readyState === 'loading') {
  window.addEventListener('DOMContentLoaded', initApp);
} else {
  initApp();
}
window.addEventListener('load', function() {
  setTimeout(triggerCurrentSlideAnimation, 200);
});
